// SPDX-License-Identifier: AGPL-3.0-only
// Tests for each command, order, structured field and key of the 3270
// terminal. The screen has 24 rows and 80 columns if a test does not tell
// a different size.
#include "openpcomm/terminal3270.h"

#include "host_script.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

/// A terminal with short functions for the tests.
struct Tester {
  Terminal3270 terminal;
  explicit Tester(Terminal3270::Options options = {}) : terminal(options) {}

  /// Do a command in the notation of the scripts.
  CommandResult host(const std::string& text) { return terminal.receive(bytes(text)); }
  /// Return the next record for the host.
  Bytes reply() { return terminal.take_output().value_or(Bytes{}); }
  /// Press a key and return the record that it sends.
  Bytes press(Key key) {
    terminal.key(key);
    return reply();
  }
  /// Type ASCII text.
  void type(const std::string& text) {
    for (const char c : text) {
      terminal.type(static_cast<unsigned char>(c));
    }
  }
  /// Return all cells.
  std::vector<DisplayCell> cells() const {
    std::vector<DisplayCell> out(terminal.size());
    terminal.render(out);
    return out;
  }
  /// Return the characters of a part of the screen.
  std::string text(int position, int length) const {
    std::string out;
    const auto all = cells();
    for (int i = position; i < position + length; ++i) {
      out += all[i].character < 0x80 ? static_cast<char>(all[i].character) : '?';
    }
    return out;
  }
};

/// Return Set Buffer Address for a position, in the notation of the scripts.
std::string at(int position) {
  char out[16];
  const Bytes address = Screen3270::encode_address(position, 1920);
  std::snprintf(out, sizeof out, "11 %02x %02x ", address[0], address[1]);
  return out;
}

}  // namespace

// ---------------------------------------------------------------------------
// Commands

TEST(write_commands) {
  for (const auto& [write, erase_write, alternate] :
       {std::tuple{"f1 ", "f5 ", "7e "}, std::tuple{"01 ", "05 ", "0d "}}) {
    Tester t({.alternate = {43, 80}});
    CHECK(t.host(erase_write + std::string("c3 \"ABC\"")) == CommandResult::Done);
    CHECK(t.host(write + std::string("c3 ") + at(1) + "\"X\"") == CommandResult::Done);
    CHECK_EQ(t.text(0, 4), "AXC ");
    CHECK(t.host(alternate + std::string("c3 \"Z\"")) == CommandResult::Done);
    CHECK_EQ(t.terminal.rows(), 43);
    CHECK_EQ(t.text(0, 4), "Z   ");
  }
}

TEST(write_control_character) {
  Tester t;
  t.host("f5 40");
  CHECK(t.terminal.inhibit() == Inhibit::System);
  CHECK(!t.terminal.take_alarm());
  t.host("f1 c6");  // Alarm and restore.
  CHECK(t.terminal.inhibit() == Inhibit::None);
  CHECK(t.terminal.take_alarm());
  CHECK(!t.terminal.take_alarm());
  t.host("f1 c8");
  CHECK(t.terminal.take_print_request());
  // Reset Modified removes the sign from each field.
  t.host("f5 c2 1d c1 \"A\" 1d 40");
  CHECK_EQ(t.press(Key::Enter), bytes("7d 40 40 11 40 c1 \"A\""));
  t.host("f1 c3");
  CHECK_EQ(t.press(Key::Enter), bytes("7d 40 40"));
}

TEST(bad_commands) {
  Tester t;
  CHECK(t.host("99") == CommandResult::BadCommand);
  CHECK(t.host("f5") == CommandResult::BadAddress);
  CHECK(t.host("f1 c3 11 5d 7f") == CommandResult::Done);
  CHECK(t.host("f1 c3 11 5e 40") == CommandResult::BadAddress);  // Position 1920.
  CHECK(t.host("f1 c3 11 5d") == CommandResult::BadAddress);
  CHECK(t.host("f1 c3 29 02 c0 40") == CommandResult::BadAddress);
  CHECK(t.host("03") == CommandResult::Done);
}

TEST(erase_all_unprotected) {
  for (const char* command : {"6f", "0f"}) {
    Tester t;
    t.host("f5 c3 1d 60 \"P\" 1d c1 \"INPUT\" 1d 60 \"Q\"");
    t.press(Key::Enter);
    CHECK(t.host(command) == CommandResult::Done);
    CHECK_EQ(t.text(0, 10), " P       Q");
    CHECK_EQ(t.terminal.cursor(), 3);
    CHECK(t.terminal.inhibit() == Inhibit::None);
    CHECK_EQ(t.press(Key::Enter), bytes("7d 40 c3"));
  }
}

TEST(read_commands) {
  for (const auto& [buffer, modified, all] : {std::tuple{"f2", "f6", "6e"}, std::tuple{"02", "06", "0e"}}) {
    Tester t;
    t.host("f5 c3 1d c1 \"AB\" 1d 60 13");
    CHECK_EQ(t.press(Key::Pa1), bytes("6c"));
    CHECK(t.host(modified) == CommandResult::Replied);
    CHECK_EQ(t.reply(), bytes("6c"));
    t.host(all);
    CHECK_EQ(t.reply(), bytes("6c 40 c4 11 40 c1 \"AB\""));
    t.host(buffer);
    const Bytes reply = t.reply();
    CHECK_EQ(Bytes(reply.begin(), reply.begin() + 9), bytes("6c 40 c4 1d c1 \"AB\" 1d 60"));
    // Empty positions are X'00' in Read Buffer.
    CHECK_EQ(reply.size(), 3u + 1920u + 2u);
  }
}

TEST(read_buffer_after_test_request) {
  Tester t;
  t.host("f5 c3 1d 40 \"A\" 13");
  CHECK_EQ(t.press(Key::SysReq), bytes("01 6c 61 02"));
  t.host("f6");
  CHECK_EQ(t.reply(), bytes("01 6c 61 02"));
  t.host("f2");
  const Bytes reply = t.reply();
  CHECK_EQ(Bytes(reply.begin(), reply.begin() + 6), bytes("f0 40 c2 1d 40 \"A\""));
  CHECK_EQ(reply.size(), 3u + 1920u + 1u);
}

TEST(read_buffer_restores_screen) {
  // Hercules saves a screen with Read Buffer. To restore it, Hercules sends
  // the same data in an Erase/Write, then the cursor position.
  for (const char* mode : {"00", "01", "02 41 42 43 45"}) {
    Tester t;
    t.host("f5 c2 1d 60 \"TITLE\" 29 02 c0 40 42 f2 \"INPUT\" 28 42 f6 \"X\" 08 a2 28 00 00 11 5b 5f 1d f0 \"END\" 11 40 c8 13");
    const auto before = t.cells();
    t.host(std::string("f3 00 00 09 00 ") + mode);
    t.host("f2");
    const Bytes saved = t.reply();
    Bytes restore = bytes("f5 c2");
    restore.insert(restore.end(), saved.begin() + 3, saved.end());
    restore.push_back(0x11);
    restore.insert(restore.end(), saved.begin() + 1, saved.begin() + 3);
    restore.push_back(0x13);
    CHECK(t.terminal.receive(restore) == CommandResult::Done);
    CHECK_EQ(t.terminal.cursor(), 8);
    const auto after = t.cells();
    for (std::size_t i = 0; i < after.size(); ++i) {
      CHECK(after[i].character == before[i].character && after[i].attribute == before[i].attribute);
    }
    // The read after the restore gives the same data. The Erase/Write resets
    // the reply mode, thus set it again.
    t.host(std::string("f3 00 00 09 00 ") + mode);
    t.host("f2");
    CHECK(t.reply() == saved);
  }
}

// ---------------------------------------------------------------------------
// Orders

TEST(order_repeat_to_address) {
  Tester t;
  t.host("f5 c3 3c 40 c5 \"*\" \"E\"");
  CHECK_EQ(t.text(0, 7), "*****E ");
  // The same address fills the screen.
  t.host("f5 c3 " + at(10) + "3c 40 4a \"-\"");
  CHECK_EQ(t.text(0, 3), "---");
  CHECK_EQ(t.text(1917, 3), "---");
  // A Graphic Escape can come before the character.
  t.host("f5 c3 3c 40 c3 08 a2 \"A\"");
  CHECK_EQ(t.cells()[2].character, U'\u2500');
  CHECK_EQ(t.cells()[3].character, U'A');
}

TEST(order_program_tab) {
  Tester t;
  // A tab at a field attribute goes to the first position of the field.
  t.host("f5 c3 1d 40 \"ABCDE\" 1d 60 \"PROT\" 1d 40 \"XYZ\"");
  t.host("f1 c3 11 40 40 05 \"1\"");
  CHECK_EQ(t.text(0, 15), " 1BCDE PROT XYZ");
  // After a character, the tab clears the remainder of the field.
  t.host("f1 c3 11 40 c1 \"2\" 05 \"3\"");
  CHECK_EQ(t.text(0, 15), " 2     PROT 3YZ");
  // After a different order, it does not.
  t.host("f5 c3 1d 40 \"ABCDE\" 1d 60 \"PROT\" 1d 40 \"XYZ\"");
  t.host("f1 c3 11 40 c2 05 \"3\"");
  CHECK_EQ(t.text(0, 15), " ABCDE PROT 3YZ");
}

TEST(order_erase_unprotected_to_address) {
  Tester t;
  t.host("f5 c3 1d 60 \"AA\" 1d 40 \"BBBB\" 1d 60 \"CC\" 1d 40 \"DD\"");
  t.host("f1 c3 11 40 c5 12 40 4d");  // From 5 to 13.
  CHECK_EQ(t.text(0, 14), " AA B    CC  D");
}

TEST(order_extended_fields) {
  Tester t;
  t.host("f5 c3 29 04 c0 60 42 f2 41 f4 45 f1 \"R\" 1d 60 \"N\"");
  DisplayCell cell = t.cells()[1];
  CHECK(cell.foreground == Color::Red);
  CHECK(cell.background == Color::Blue);
  CHECK(cell.underline);
  CHECK(t.cells()[3].foreground == Color::ProtectedNormal);
  // Modify Field changes only the named attributes.
  t.host("f1 c3 11 40 40 2c 01 42 f6");
  cell = t.cells()[1];
  CHECK(cell.foreground == Color::Yellow);
  CHECK(cell.underline);
  // It does nothing at a position without a field attribute.
  CHECK(t.host("f1 c3 11 40 c1 2c 01 c0 40") == CommandResult::Done);
  CHECK_EQ(t.text(1, 1), "R");
}

TEST(order_set_attribute) {
  Tester t;
  t.host("f5 c3 1d 60 28 42 f4 28 41 f2 \"G\" 28 00 00 \"N\" 28 43 f1 c5");
  CHECK(t.cells()[1].foreground == Color::Green);
  CHECK(t.cells()[1].reverse);
  CHECK(t.cells()[2].foreground == Color::ProtectedNormal);
  CHECK_EQ(t.cells()[3].character, U'\u250c');
}

TEST(hidden_and_intense_fields) {
  Tester t;
  t.host("f5 c3 1d 4d \"SECRET\" 1d e8 \"BRIGHT\" 08 a2");
  CHECK_EQ(t.text(1, 6), "      ");
  CHECK_EQ(t.text(8, 6), "BRIGHT");
  CHECK(t.cells()[8].intense);
  CHECK(t.cells()[8].foreground == Color::ProtectedIntense);
  CHECK(t.cells()[7].attribute);
}

TEST(address_formats) {
  Tester t;
  // A 14-bit address and a 12-bit address of the same position.
  t.host("f5 c3 11 00 50 \"A\" 11 c1 50 \"B\"");
  CHECK_EQ(t.text(80, 1), "B");
  CHECK_EQ(Screen3270::encode_address(0, 1920), bytes("40 40"));
  CHECK_EQ(Screen3270::encode_address(1919, 1920), bytes("5d 7f"));
  CHECK_EQ(Screen3270::encode_address(5000, 16000), bytes("13 88"));
  CHECK_EQ(Screen3270::encode_address(33 * 64 + 48, 3440), bytes("61 f0"));
}

// ---------------------------------------------------------------------------
// Reply modes and structured fields

TEST(reply_modes) {
  Tester t;
  const std::string screen = "f1 c3 11 40 40 29 03 c0 c1 42 f2 41 f1 28 42 f4 \"A\" 28 00 00 \"B\" 1d 60";
  t.host("f5 c3");
  t.host(screen);
  t.host("f2");
  Bytes reply = t.reply();
  CHECK_EQ(Bytes(reply.begin() + 3, reply.begin() + 9), bytes("1d c1 \"AB\" 1d 60"));
  CHECK(t.host("f3 00 05 09 00 01") == CommandResult::Done);
  t.host("f2");
  reply = t.reply();
  CHECK_EQ(Bytes(reply.begin() + 3, reply.begin() + 17), bytes("29 03 c0 c1 41 f1 42 f2 \"AB\" 29 01 c0 60"));
  // The Character mode sends the attributes that the host selects.
  CHECK(t.host("f3 00 07 09 00 02 42 41") == CommandResult::Done);
  t.host("f2");
  reply = t.reply();
  CHECK_EQ(Bytes(reply.begin() + 3, reply.begin() + 23),
           bytes("29 03 c0 c1 41 f1 42 f2 28 42 f4 \"A\" 28 42 00 \"B\" 29 01 c0 60"));
  CHECK_EQ(t.press(Key::Enter), bytes("7d 40 40 11 40 c1 28 42 f4 \"A\" 28 42 00 \"B\""));
  CHECK(t.host("f3 00 05 09 00 03") == CommandResult::BadCommand);
}

TEST(structured_field_outbound_3270) {
  for (const char* command : {"f3 ", "11 "}) {
    Tester t;
    CHECK(t.host(command + std::string("00 09 40 00 f5 c3 \"ABC\" 00 06 40 00 f1 c6")) == CommandResult::Done);
    CHECK_EQ(t.text(0, 3), "ABC");
    CHECK(t.terminal.take_alarm());
    // The length 0 is for the last field.
    CHECK(t.host(command + std::string("00 00 40 00 f5 c3 \"DEF\"")) == CommandResult::Done);
    CHECK_EQ(t.text(0, 3), "DEF");
    CHECK(t.host(command + std::string("00 06 40 05 f5 c3")) == CommandResult::BadCommand);
    CHECK(t.host(command + std::string("00 02")) == CommandResult::BadCommand);
    CHECK(t.host(command + std::string("00 06 77 00 00 00")) == CommandResult::BadCommand);
  }
}

TEST(structured_field_erase_reset) {
  Tester t({.alternate = {27, 132}});
  CHECK(t.host("f3 00 04 03 80") == CommandResult::Done);
  CHECK_EQ(t.terminal.columns(), 132);
  CHECK(t.host("f3 00 04 03 00") == CommandResult::Done);
  CHECK_EQ(t.terminal.columns(), 80);
  CHECK(t.host("f3 00 04 03 01") == CommandResult::BadCommand);
}

TEST(structured_field_read_partition) {
  Tester t;
  t.host("f5 c3 1d c1 \"A\" 1d 60");
  CHECK(t.host("f3 00 05 01 00 f6") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("61 40 40 11 40 c1 \"A\""));
  CHECK(t.host("f3 00 05 01 00 6e") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("61 40 40 11 40 c1 \"A\""));
  CHECK(t.host("f3 00 05 01 00 f2") == CommandResult::Replied);
  CHECK_EQ(t.reply().size(), 3u + 1920u + 2u);
}

TEST(query_replies) {
  Tester t({.alternate = {27, 132}});
  CHECK(t.host("f3 00 05 01 ff 02") == CommandResult::Replied);
  const Bytes all = t.reply();
  CHECK_EQ(+all[0], 0x88);
  // Read the list of replies and compare it with the summary.
  Bytes codes;
  Bytes summary;
  std::size_t at = 1;
  while (at + 4 <= all.size()) {
    const int length = read16(all, at);
    CHECK_EQ(+all[at + 2], 0x81);
    codes.push_back(all[at + 3]);
    if (all[at + 3] == 0x80) {
      summary.assign(all.begin() + at + 4, all.begin() + at + length);
    }
    at += length;
  }
  CHECK_EQ(at, all.size());
  CHECK_EQ(codes, summary);
  CHECK_EQ(codes, bytes("80 81 84 85 86 87 88 95 a6"));
  // A list with one known reply, one unknown reply, and only an unknown one.
  CHECK(t.host("f3 00 08 01 ff 03 00 81 96") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("88 00 17 81 81 01 00 00 84 00 1b 01 00 0a 02 e5 00 02 00 6f 09 0c 0d ec"));
  CHECK(t.host("f3 00 07 01 ff 03 00 96") == CommandResult::Replied);
  CHECK_EQ(t.reply(), bytes("88 00 04 81 ff"));
  CHECK(t.host("f3 00 06 01 ff 03 80") == CommandResult::Replied);
  CHECK_EQ(t.reply(), all);
}

TEST(partitions) {
  Tester t;
  // Partition 1 has the top 12 rows. Partition 2 has the 12 rows below, and
  // its screen has 24 rows.
  CHECK(t.host("f3 00 12 0c 01 00 00 00 0c 00 50 00 00 00 00 00 0c 00 50 "
               "00 12 0c 02 00 00 00 18 00 50 00 0c 00 00 00 0c 00 50") == CommandResult::Done);
  t.host("f3 00 09 40 01 f5 c3 \"TOP\" 00 0e 40 02 f5 c3 1d c1 \"LOW\" 1d 60 13");
  t.host("f3 00 0e 40 02 f1 c2 " + at(15 * 80) + "\"ROW15\"");
  CHECK_EQ(t.text(0, 3), "TOP");
  CHECK_EQ(t.text(12 * 80, 4), " LOW");
  // Move the window of partition 2.
  CHECK(t.host("f3 00 08 0b 02 00 04 00 00") == CommandResult::Done);
  CHECK_EQ(t.text((12 + 11) * 80, 5), "ROW15");
  // Activate it and press Enter. The reply goes into a structured field.
  CHECK(t.host("f3 00 04 0e 02") == CommandResult::Done);
  CHECK_EQ(t.press(Key::Enter), bytes("88 00 0d 80 02 7d 40 c5 11 40 c1 \"LOW\""));
  // A mouse click in partition 1 makes it active.
  t.host("f3 00 06 40 02 f1 c2");
  t.terminal.point(81);
  CHECK_EQ(t.press(Key::Pf1), bytes("88 00 0a 80 01 f1 c1 d1 \"TOP\""));
  CHECK(t.host("f3 00 04 0d 02 00 04 0d 01") == CommandResult::Done);
  // Without partitions, the terminal has its usual screen again.
  t.host("f5 c3 \"BACK\"");
  CHECK_EQ(t.text(0, 4), "BACK");
  // The window must be on the display.
  CHECK(t.host("f3 00 12 0c 01 00 00 00 0c 00 50 00 0e 00 00 00 0c 00 50") == CommandResult::BadCommand);
}

// ---------------------------------------------------------------------------
// Keys

TEST(attention_keys) {
  const std::pair<Key, const char*> keys[] = {
      {Key::Enter, "7d 40 40"}, {Key::Pa1, "6c"},           {Key::Pa2, "6e"},         {Key::Pa3, "6b"},
      {Key::Clear, "6d"},       {Key::Pf1, "f1 40 40"},     {Key::Pf9, "f9 40 40"},   {Key::Pf10, "7a 40 40"},
      {Key::Pf12, "7c 40 40"},  {Key::Pf13, "c1 40 40"},    {Key::Pf21, "c9 40 40"},  {Key::Pf22, "4a 40 40"},
      {Key::Pf24, "4c 40 40"}};
  for (const auto& [key, reply] : keys) {
    Tester t;
    t.host("f5 c3");
    CHECK_EQ(t.press(key), bytes(reply));
    CHECK(t.terminal.inhibit() == Inhibit::Wait);
    // A locked keyboard sends nothing.
    CHECK_EQ(t.press(key), Bytes{});
  }
}

TEST(type_in_fields) {
  Tester t;
  // An input field of 3, a skip field, and a numeric field of 3.
  t.host("f5 c3 1d 40 13 00 00 00 1d f0 \"S\" 1d 50 00 00 00 1d 60");
  t.type("abc");
  // The cursor goes over the skip field.
  CHECK_EQ(t.terminal.cursor(), 7);
  t.type("x");
  CHECK(t.terminal.inhibit() == Inhibit::NumericOnly);
  t.type("1");
  CHECK_EQ(t.text(7, 1), " ");
  t.press(Key::Reset);
  t.type("-1.");
  CHECK_EQ(t.press(Key::Enter), bytes("7d 40 4b 11 40 c1 \"abc\" 11 40 c7 \"-1.\""));
}

TEST(protected_field) {
  Tester t;
  t.host("f5 c3 1d 60 13 \"P\" 1d 40");
  t.type("x");
  CHECK(t.terminal.inhibit() == Inhibit::ProtectedField);
  t.press(Key::Reset);
  CHECK(t.terminal.inhibit() == Inhibit::None);
  CHECK_EQ(t.text(1, 1), "P");
  // The position of an attribute is also protected.
  t.terminal.point(0);
  t.type("x");
  CHECK(t.terminal.inhibit() == Inhibit::ProtectedField);
}

TEST(insert_mode) {
  Tester t;
  t.host("f5 c3 1d 40 13 \"AC\" 00 1d 60");
  t.press(Key::Right);
  t.press(Key::Insert);
  CHECK(t.terminal.insert_mode());
  t.type("b");
  CHECK_EQ(t.text(1, 3), "AbC");
  // The field is full.
  t.type("d");
  CHECK(t.terminal.inhibit() == Inhibit::FieldFull);
  CHECK_EQ(t.text(1, 3), "AbC");
  t.press(Key::Reset);
  CHECK(!t.terminal.insert_mode());
}

TEST(delete_and_erase) {
  Tester t;
  t.host("f5 c3 1d 40 13 \"ABCD\" 1d 60");
  t.press(Key::Right);
  t.press(Key::Delete);
  CHECK_EQ(t.text(1, 4), "ACD ");
  t.press(Key::Backspace);
  CHECK_EQ(t.text(1, 4), "CD  ");
  CHECK_EQ(t.terminal.cursor(), 1);
  t.press(Key::Right);
  t.press(Key::EraseEndOfField);
  CHECK_EQ(t.text(1, 4), "C   ");
  CHECK_EQ(t.press(Key::Enter), bytes("7d 40 c2 11 40 c1 \"C\""));
  t.host("f1 c2");
  t.press(Key::EraseInput);
  CHECK_EQ(t.press(Key::Enter), bytes("7d 40 c1"));
}

TEST(move_keys) {
  Tester t;
  // Input fields start at 11, 101 and 171.
  t.host("f5 c3 " + at(10) + "1d 40 " + at(20) + "1d 60 " + at(100) + "1d 40 " + at(110) + "1d 60 " + at(170) +
         "1d 40 " + at(180) + "1d 60");
  const auto cursor_after = [&](Key key) {
    t.press(key);
    return t.terminal.cursor();
  };
  CHECK_EQ(cursor_after(Key::Tab), 11);
  CHECK_EQ(cursor_after(Key::Tab), 101);
  CHECK_EQ(cursor_after(Key::Right), 102);
  CHECK_EQ(cursor_after(Key::BackTab), 101);
  CHECK_EQ(cursor_after(Key::BackTab), 11);
  CHECK_EQ(cursor_after(Key::BackTab), 171);
  CHECK_EQ(cursor_after(Key::Tab), 11);
  CHECK_EQ(cursor_after(Key::NewLine), 101);
  CHECK_EQ(cursor_after(Key::Home), 11);
  CHECK_EQ(cursor_after(Key::Up), 11 + 23 * 80);
  CHECK_EQ(cursor_after(Key::Down), 11);
  CHECK_EQ(cursor_after(Key::Left), 10);
  t.terminal.point(0);
  CHECK_EQ(cursor_after(Key::Left), 1919);
}

TEST(duplicate_and_field_mark) {
  Tester t;
  t.host("f5 c3 1d 40 13 00 00 00 1d 60 1d 40 00 00 1d 60");
  t.press(Key::FieldMark);
  t.press(Key::Duplicate);
  CHECK_EQ(t.terminal.cursor(), 6);
  CHECK_EQ(t.text(1, 2), ";*");
  CHECK_EQ(t.press(Key::Enter), bytes("7d 40 c6 11 40 c1 1e 1c"));
}

TEST(light_pen) {
  Tester t;
  t.host("f5 c3 1d 64 \"?ONE\" 1d 64 \" TWO\" 1d 64 \"&THREE\" 1d 60 \"NO\"");
  CHECK(t.terminal.active_screen().can_select(2) && t.terminal.active_screen().can_select(7) && !t.terminal.active_screen().can_select(20));
  t.terminal.point(2);
  CHECK_EQ(t.press(Key::CursorSelect), Bytes{});
  CHECK_EQ(t.text(1, 4), ">ONE");
  t.terminal.point(7);
  // The Selector Pen AID sends only addresses.
  CHECK_EQ(t.press(Key::CursorSelect), bytes("7e 40 c7 11 40 c1 11 40 c6"));
  t.host("f1 c3");
  t.terminal.point(12);
  CHECK_EQ(t.press(Key::CursorSelect), bytes("7d 40 4c 11 40 4b \"&THREE\""));
  t.host("f1 c3");
  t.terminal.point(20);
  CHECK_EQ(t.press(Key::CursorSelect), Bytes{});
  CHECK(t.terminal.inhibit() == Inhibit::ProtectedField);
}

TEST(unformatted_screen) {
  Tester t;
  t.host("f5 c3 \"READY\" 13");
  t.type("LOGON");
  CHECK_EQ(t.press(Key::Enter), bytes("7d 40 4a \"READYLOGON\""));
  t.host("f1 c2");
  CHECK_EQ(t.press(Key::Clear), bytes("6d"));
  CHECK_EQ(t.text(0, 10), "          ");
  CHECK_EQ(t.terminal.cursor(), 0);
}

TEST(field_wraps_at_the_end) {
  Tester t;
  t.host("f5 c3 " + at(1917) + "1d 40 13 00 00 00 1d 60");
  t.type("wrap");
  CHECK(t.terminal.inhibit() == Inhibit::ProtectedField);
  CHECK_EQ(t.text(1918, 2) + t.text(0, 1), "wra");
}

TEST(large_screens) {
  // All sizes up to 16,383 positions. Each one uses its full area.
  for (const ScreenSize size : {ScreenSize{24, 80}, {32, 80}, {43, 80}, {27, 132}, {62, 160}, {127, 129}}) {
    Tester t({.alternate = size});
    t.host("7e c3");
    CHECK_EQ(t.terminal.size(), size.rows * size.columns);
    t.terminal.point(t.terminal.size() - 1);
    t.type("E");
    Bytes expected{0x7d};
    append(expected, Screen3270::encode_address(0, t.terminal.size()));
    append(expected, bytes("\"E\""));
    CHECK_EQ(t.press(Key::Enter), expected);
  }
  // A size that is too large gives the default size.
  Tester t({.alternate = {128, 128}});
  t.host("7e c3");
  CHECK_EQ(t.terminal.size(), 1920);
}

TEST(screen_image_finds_changes) {
  Tester t;
  ScreenImage image;
  CHECK_EQ(image.update(t.terminal).size(), 24u);
  CHECK(image.update(t.terminal).empty());
  t.host("f5 c3 \"AB\" " + at(85) + "\"C\"");
  const auto runs = image.update(t.terminal);
  CHECK_EQ(runs.size(), 2u);
  CHECK((runs[0] == CellRun{0, 0, 2}));
  CHECK((runs[1] == CellRun{1, 5, 1}));
}

TEST(random_data_is_safe) {
  // The sanitizers find errors in the memory. The numbers are the same on
  // each run.
  std::uint32_t state = 1;
  const auto random = [&state] { return state = state * 1664525 + 1013904223, state >> 16; };
  const std::uint8_t commands[] = {0xf1, 0xf5, 0x7e, 0xf3, 0xf3, 0xf3, 0x6f, 0xf2, 0xf6};
  const std::uint8_t orders[] = {0x1d, 0x29, 0x2c, 0x11, 0x28, 0x13, 0x05, 0x3c, 0x12, 0x08};
  Tester t({.alternate = {43, 80}});
  for (int i = 0; i < 20000; ++i) {
    Bytes record{commands[random() % std::size(commands)]};
    if (record[0] == 0xf3) {
      append(record, Bytes{0, 0, static_cast<std::uint8_t>(random() % 16), static_cast<std::uint8_t>(random() % 3)});
    }
    for (unsigned count = random() % 40; count > 0; --count) {
      const unsigned kind = random() % 4;
      record.push_back(kind == 0   ? orders[random() % std::size(orders)]
                       : kind == 1 ? static_cast<std::uint8_t>(random() % 4)
                                   : static_cast<std::uint8_t>(random()));
    }
    t.terminal.receive(record);
    t.terminal.set_inhibit(Inhibit::None);
    t.terminal.point(static_cast<int>(random()));
    t.terminal.key(static_cast<Key>(random() % (static_cast<unsigned>(Key::CursorSelect) + 1)));
    t.terminal.set_inhibit(Inhibit::None);
    t.terminal.type(U'a' + random() % 26);
    t.cells();
    while (t.terminal.take_output()) {
    }
  }
}

TEST(word_and_field_keys_3270) {
  Tester t;
  // A protected text, then an input field from 11 to 29.
  t.host("F5 C3 " + at(0) + "1D F0 \"MENU ONE\"" + at(10) + "1D 40 \"ab  cde f\"" + at(30) + "1D F0 \"end\"");
  const auto cursor = [&] { return t.terminal.cursor(); };
  t.terminal.point(11);
  t.press(Key::NextWord);
  CHECK_EQ(cursor(), 15);
  t.press(Key::NextWord);
  CHECK_EQ(cursor(), 19);
  t.press(Key::PreviousWord);
  CHECK_EQ(cursor(), 15);
  t.press(Key::DeleteWord);
  CHECK_EQ(t.text(11, 6), "ab  f ");
  t.press(Key::EndOfField);
  CHECK_EQ(cursor(), 16);
  t.press(Key::FastLeft);
  CHECK_EQ(cursor(), 14);
  t.press(Key::FastDown);
  CHECK_EQ(cursor(), 174);
  // Outside an input field, the keyboard locks.
  t.press(Key::DeleteWord);
  CHECK_EQ(t.terminal.inhibit() == Inhibit::ProtectedField, true);
  t.press(Key::Reset);
  t.terminal.point(13);
  t.press(Key::EraseField);
  CHECK_EQ(cursor(), 11);
  CHECK_EQ(t.text(11, 6), "      ");
  t.press(Key::EndOfField);
  CHECK_EQ(cursor(), 11);
  // The word at the end of the full field.
  t.type("0123456789 abcdefgh");
  CHECK_EQ(t.terminal.inhibit() == Inhibit::None, true);
  t.terminal.point(22);
  t.press(Key::EndOfField);
  CHECK_EQ(cursor(), 29);
  t.terminal.point(22);
  t.press(Key::DeleteWord);
  CHECK_EQ(t.text(11, 19), "0123456789         ");
}
