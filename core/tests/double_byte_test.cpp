// SPDX-License-Identifier: AGPL-3.0-only
// Two-byte characters. The examples for a 3270 are in chapter 12 of the 3270
// Data Stream Programmer's Reference, GA23-0059. The ones for a 5250 are in
// appendix A of the IBM 5494 Functions Reference, SC30-3533.
#include <random>

#include "openpcomm/codepage.h"
#include "terminal3270_tester.h"
#include "terminal5250_tester.h"
#include "test.h"

using namespace openpcomm;

namespace {

constexpr char32_t kA = U'\u30a2';      // X'4381'
constexpr char32_t kSun = U'\u65e5';    // X'4562'

/// A Japanese 3270 terminal with one input field at the top of the screen.
struct Japanese : test::Tester {
  /// @param data        The bytes of the field.
  /// @param attributes  The attributes after the type of the field. The usual
  ///                    one permits Shift Out and Shift In from the user.
  /// @param count       The number of attributes.
  explicit Japanese(const std::string& data, const std::string& attributes = "fe 01", int count = 1)
      : Tester(Terminal3270::Options{.codepage = CodePage::find(939), .graphics = false}) {
    const int length = static_cast<int>(test::bytes(data).size());
    host("7e c3 11 40 40 29 0" + std::to_string(count + 1) + " c0 40 " + attributes + " " + data + " 1d 60 " + test::at(1) +
         "13");
    size = length;
  }
  int size = 0;

  /// Return the codes of the field.
  std::string field() const {
    Bytes codes = terminal.active_screen().codes();
    return test::words(ByteView(codes).subspan(1, static_cast<std::size_t>(size)));
  }
  /// Move the cursor to a place in the field, from 0.
  void go(int place) { terminal.point(place + 1); }
  /// Return the place of the cursor in the field.
  int place() const { return terminal.cursor() - 1; }
};

}  // namespace

TEST(double_byte_replaces_one_byte_characters) {
  Japanese t("c1 c2 c3 c4 c5 c6");
  t.go(1);
  t.terminal.type(kA);
  CHECK_EQ(t.field(), "c1 0e 43 81 0f c6");
  CHECK_EQ(t.place(), 4);
  // The next character goes before the Shift In.
  t.go(4);
  t.terminal.type(kSun);
  CHECK_EQ(t.terminal.inhibit(), Inhibit::FieldFull);
}

TEST(double_byte_joins_the_next_characters) {
  Japanese t("c1 c2 0e 43 82 43 83 0f 00");
  t.go(1);
  t.terminal.type(kA);
  CHECK_EQ(t.field(), "c1 0e 43 81 43 83 0f 00 00");
}

TEST(double_byte_ends_for_a_one_byte_character) {
  Japanese t("0e 43 81 43 82 43 83 43 84 43 85 0f");
  t.go(3);
  t.type("A");
  CHECK_EQ(t.field(), "0e 43 81 0f c1 40 0e 43 84 43 85 0f");
  CHECK_EQ(t.place(), 5);
  // At the last character, no Shift Out is necessary.
  Japanese last("0e 43 81 43 82 0f f1");
  last.go(3);
  last.type("A");
  CHECK_EQ(last.field(), "0e 43 81 0f c1 40 f1");
}

TEST(double_byte_types_a_text) {
  Japanese t("00 00 00 00 00 00 00 00 00 00 00 00");
  t.type("A");
  t.terminal.type(kSun);
  t.terminal.type(kA);
  t.type("B");
  CHECK_EQ(t.field(), "c1 0e 45 62 43 81 0f c2 00 00 00 00");
  CHECK_EQ(t.place(), 8);
  const auto cells = t.cells();
  CHECK_EQ(cells[3].character, kSun);
  CHECK(cells[3].wide && !cells[4].wide && cells[4].character == U' ');
  CHECK_EQ(cells[5].character, kA);
  CHECK_EQ(cells[8].character, U'B');
  // The host gets all bytes that are not empty.
  CHECK_EQ(t.press(Key::Enter), test::bytes("7d 40 c9 11 40 c1 c1 0e 45 62 43 81 0f c2"));
}

TEST(double_byte_insert) {
  Japanese t("c1 c2 00 00 00 00 00");
  t.terminal.key(Key::Insert);
  t.go(1);
  t.terminal.type(kA);
  CHECK_EQ(t.field(), "c1 0e 43 81 0f c2 00");
  // This character needs two positions, and there is only one.
  t.terminal.type(kSun);
  CHECK_EQ(t.terminal.inhibit(), Inhibit::FieldFull);
  CHECK_EQ(t.field(), "c1 0e 43 81 0f c2 00");

  // Between two-byte characters, one letter needs three positions.
  Japanese inner("0e 43 81 43 82 0f f1 00 00 00");
  inner.terminal.key(Key::Insert);
  inner.go(3);
  inner.type("A");
  CHECK_EQ(inner.field(), "0e 43 81 0f c1 0e 43 82 0f f1");
  // Before the first character, it goes before the Shift Out.
  Japanese first("0e 43 81 0f f1 00");
  first.terminal.key(Key::Insert);
  first.go(1);
  first.type("A");
  CHECK_EQ(first.field(), "c1 0e 43 81 0f f1");
  // Empty positions between Shift Out and Shift In are not free.
  Japanese closed("c1 0e 00 00 00 00 0f");
  closed.terminal.key(Key::Insert);
  closed.type("A");
  CHECK_EQ(closed.terminal.inhibit(), Inhibit::FieldFull);
}

TEST(double_byte_delete) {
  Japanese t("c1 0e 43 81 43 82 0f c2 00");
  t.go(2);
  t.terminal.key(Key::Delete);
  CHECK_EQ(t.field(), "c1 0e 43 82 0f c2 00 00 00");
  // The key does not delete one Shift Out or Shift In.
  t.go(1);
  t.terminal.key(Key::Delete);
  CHECK_EQ(t.field(), "c1 0e 43 82 0f c2 00 00 00");
  t.go(5);
  t.terminal.key(Key::Backspace);
  CHECK_EQ(t.field(), "c1 c2 00 00 00 00 00 00 00");
  CHECK_EQ(t.place(), 1);

  Japanese pair("c1 0e 0f c2");
  pair.go(1);
  pair.terminal.key(Key::Delete);
  CHECK_EQ(pair.field(), "c1 c2 00 00");
}

TEST(double_byte_erase_to_the_end) {
  Japanese t("c1 0e 43 81 43 82 0f c2");
  t.go(4);
  t.terminal.key(Key::EraseEndOfField);
  CHECK_EQ(t.field(), "c1 0e 43 81 0f 00 00 00");
}

TEST(double_byte_field_with_only_two_byte_characters) {
  // The character set X'F8' of the field. The last position is too small.
  Japanese t("43 82 00 00 00 00 00", "43 f8");
  CHECK_EQ(t.cells()[1].character, U'\u30a4');
  t.terminal.type(kA);
  // A letter of the keyboard becomes a wide letter.
  t.type("A");
  CHECK_EQ(t.field(), "43 81 42 c1 00 00 00");
  t.terminal.key(Key::Insert);
  t.go(0);
  t.terminal.type(kSun);
  CHECK_EQ(t.field(), "45 62 43 81 42 c1 00");
  t.terminal.type(kSun);
  CHECK_EQ(t.terminal.inhibit(), Inhibit::FieldFull);
  t.terminal.key(Key::Reset);
  t.go(0);
  t.terminal.key(Key::Delete);
  CHECK_EQ(t.field(), "43 81 42 c1 00 00 00");
  // The empty characters do not go to the host.
  CHECK_EQ(t.press(Key::Enter), test::bytes("7d 40 c1 11 40 c1 43 81 42 c1"));
}

TEST(double_byte_marks) {
  // Without the permission of the host, the user cannot add a Shift Out.
  Japanese t("c1 00 00 00 00 0e 43 81 0f", "fe 00");
  t.terminal.type(kA);
  CHECK_EQ(t.terminal.inhibit(), Inhibit::WrongSet);
  t.terminal.key(Key::Reset);
  // It is possible between the ones of the host.
  t.go(6);
  t.terminal.type(kSun);
  CHECK_EQ(t.field(), "c1 00 00 00 00 0e 45 62 0f");

  // In the character mode, the characters have an attribute.
  Japanese mode("00 00 00 00", "fe 00");
  mode.host("f3 00 08 09 00 02 43 00 00");
  mode.host("f3 00 06 09 00 02 43");
  mode.go(0);
  mode.terminal.type(kA);
  mode.type("A");
  CHECK_EQ(mode.field(), "43 81 c1 00");
  CHECK_EQ(mode.press(Key::Enter), test::bytes("7d 40 c4 11 40 c1 28 43 f8 43 81 28 43 00 c1"));
}

TEST(double_byte_cursor) {
  Japanese t("c1 0e 43 81 43 82 0f c2");
  t.go(2);
  t.terminal.key(Key::Right);
  CHECK_EQ(t.place(), 4);
  t.terminal.key(Key::Left);
  CHECK_EQ(t.place(), 2);
  // A click on the second half goes to the character.
  t.go(5);
  CHECK_EQ(t.place(), 4);
  // Insert Cursor on the second half does the same.
  t.host("f1 c3 " + test::at(4) + "13");
  CHECK_EQ(t.place(), 2);
}

TEST(double_byte_repeat_to_address) {
  Japanese t("0e 00 00 00 00 0f");
  t.host("f1 c3 " + test::at(2) + "3c" + test::at(6).substr(2) + "43 81");
  CHECK_EQ(t.field(), "0e 43 81 43 81 0f");
  // A half of a character is an error.
  CHECK(t.host("f1 c3 " + test::at(2) + "3c" + test::at(5).substr(2) + "43 81") == CommandResult::BadAddress);
}

TEST(double_byte_query_replies) {
  test::Tester t(Terminal3270::Options{.codepage = CodePage::find(939), .graphics = false});
  t.host("f3 00 05 01 ff 02");
  const std::string reply = test::words(t.reply());
  // The set of the code page, the APL set, and the set X'80' with the ID X'F8'.
  CHECK(reply.find("85 8e 00 09 0c 00 00 00 00 0b 00 10 00 09 0c 00 00 04 94 04 03 01 00 f1 09 0c 00 00 03 c3 01 36 "
                   "80 20 f8 12 0c 41 7f 01 72 01 2c") != std::string::npos);
  CHECK(reply.find("00 0b 81 91 00 03 01 80 03 02 01") != std::string::npos);
}

TEST(double_byte_keeps_characters_complete) {
  // Random keys must not make a half of a character.
  std::mt19937 random(7);
  for (int round = 0; round < 60; ++round) {
    Japanese t("c1 0e 43 81 43 82 0f c2 00 00 00 00 0e 43 83 0f 00 00 00 00 00");
    for (int i = 0; i < 80; ++i) {
      t.terminal.key(Key::Reset);
      if (random() % 2 == 0) {
        t.terminal.key(Key::Insert);
      }
      switch (random() % 8) {
        case 0: t.terminal.key(Key::Delete); break;
        case 1: t.terminal.key(Key::Backspace); break;
        case 2: t.terminal.key(random() % 8 == 0 ? Key::EraseEndOfField : Key::Right); break;
        case 3: t.go(static_cast<int>(random() % 21)); break;
        case 4:
        case 5: t.type("x"); break;
        default: t.terminal.type(kA); break;
      }
      const auto parts = t.terminal.active_screen().cell_parts();
      bool shifted = false;
      for (int at = 1; at <= t.size; ++at) {
        CHECK(parts[at] != CellPart::Dead);
        CHECK(parts[at] != CellPart::ShiftOut || !shifted);
        CHECK(parts[at] != CellPart::ShiftIn || shifted);
        shifted = parts[at] == CellPart::ShiftOut || (shifted && parts[at] != CellPart::ShiftIn);
      }
      CHECK(!shifted);
    }
  }
}

TEST(double_byte_character_in_two_rows) {
  // There are no fields, and the halves of X'4381' are in two rows.
  test::Tester t(Terminal3270::Options{.codepage = CodePage::find(939), .graphics = false});
  t.host("f5 c3 " + test::at(78) + "0e 43 81 43 82 0f");
  t.terminal.point(79);
  t.type("A");
  const Bytes codes = t.terminal.active_screen().codes();
  CHECK_EQ(test::words(ByteView(codes).subspan(78, 6)), "0e c1 81 43 82 0f");
  CHECK_EQ(t.terminal.cursor(), 80);
}

// ---------------------------------------------------------------------------
// 5250

namespace {

/// A Japanese 5250 terminal with one input field at row 1, column 2.
struct Japanese5250 : test::Tester5250 {
  /// @param type    The second byte of the field control word X'82'.
  /// @param length  The length of the field.
  Japanese5250(const std::string& type, int length)
      : Tester5250({.model = *Model5250::find("5555-C01"), .codepage = CodePage::find(939)}), size(length) {
    host("04 40 04 11 00 08 11 01 01 1D 40 00 82 " + type + " 20 " + test::words(Bytes{0, static_cast<std::uint8_t>(length)}) +
         " 13 01 02 04 52 00 08");
  }
  int size;

  /// Return the codes of the field.
  std::string field() const { return test::words(terminal.screen().field_text(0)); }
};

}  // namespace

TEST(double_byte_5250_open_field) {
  Japanese5250 t("80", 10);
  t.type("A");
  t.terminal.type(kSun);
  t.terminal.type(kA);
  t.type("B");
  CHECK_EQ(t.field(), "c1 0e 45 62 43 81 0f c2 00 00");
  CHECK_EQ(t.cells()[3].character, kSun);
  CHECK(t.cells()[3].wide);
  CHECK_EQ(t.press(Key::Enter), test::bytes("01 0A F1 11 01 02 C1 0E 45 62 43 81 0F C2"));
}

TEST(double_byte_5250_only_field) {
  Japanese5250 t("00", 8);
  CHECK_EQ(t.field(), "0e 00 00 00 00 00 00 0f");
  t.terminal.type(kSun);
  t.type("A");
  CHECK_EQ(t.field(), "0e 45 62 42 c1 00 00 0f");
  CHECK_EQ(t.cursor(), "1,7");
  CHECK_EQ(t.press(Key::Enter), test::bytes("01 07 F1 11 01 02 0E 45 62 42 C1 40 40 0F"));
}

TEST(double_byte_5250_only_field_with_outer_marks) {
  Japanese5250 t("20", 6);
  CHECK_EQ(t.field(), "00 00 00 00 00 00");
  t.terminal.type(kSun);
  t.terminal.type(kA);
  CHECK_EQ(t.field(), "45 62 43 81 00 00");
  CHECK_EQ(t.cells()[1].character, kSun);
  // The address has a different code before it.
  CHECK_EQ(t.press(Key::Enter), test::bytes("01 06 F1 04 01 02 45 62 43 81"));
}

TEST(double_byte_5250_either_field) {
  Japanese5250 t("40", 8);
  t.type("AB");
  CHECK_EQ(t.field(), "c1 c2 00 00 00 00 00 00");
  // Only the first character can change the type.
  t.terminal.type(kSun);
  CHECK_EQ(t.terminal.error_code(), 60);
  t.terminal.key(Key::Reset);
  t.terminal.key(Key::BackTab);
  t.terminal.type(kSun);
  CHECK_EQ(t.field(), "0e 45 62 00 00 00 00 0f");
  t.terminal.type(kA);
  CHECK_EQ(t.field(), "0e 45 62 43 81 00 00 0f");
  t.terminal.key(Key::BackTab);
  t.type("x");
  CHECK_EQ(t.field(), "a7 00 00 00 00 00 00 00");
}

TEST(double_byte_5250_field_without_two_byte_characters) {
  test::Tester5250 t({.model = *Model5250::find("5555-C01"), .codepage = CodePage::find(939)});
  t.host("04 40 04 11 00 08 11 01 01 1D 40 00 20 00 08 13 01 02 04 52 00 08");
  t.terminal.type(kSun);
  CHECK_EQ(t.terminal.error_code(), 60);
}

TEST(double_byte_5250_continued_field) {
  // Two parts with 8 positions in two rows.
  test::Tester5250 t({.model = *Model5250::find("5555-C01"), .codepage = CodePage::find(939)});
  t.host("04 40 04 11 00 08 11 01 01 1D 40 00 86 01 82 00 20 00 06 11 02 01 1D 40 00 86 02 82 00 20 00 06 13 01 02 "
         "04 52 00 08");
  CHECK_EQ(test::words(t.terminal.screen().field_text(0)), "0e 00 00 00 00 0f 0e 00 00 00 00 0f");
  for (const char32_t c : {kSun, kA, kSun}) {
    t.terminal.type(c);
  }
  CHECK_EQ(test::words(t.terminal.screen().field_text(0)), "0e 45 62 43 81 0f 0e 45 62 00 00 0f");
  // The host gets no marks between the parts.
  CHECK_EQ(t.press(Key::Enter), test::bytes("02 05 F1 11 01 02 0E 45 62 43 81 45 62 40 40 0F"));

  // Write Data puts a text in the parts of an open field.
  t.host("04 40 04 11 00 08 11 01 01 1D 40 00 86 01 82 80 20 00 06 11 02 01 1D 40 00 86 02 82 80 20 00 06 "
         "11 01 02 15 00 0E D9 54 80 00 C1 0E 45 62 43 81 0F C2");
  CHECK_EQ(test::words(t.terminal.screen().field_text(0)), "c1 0e 45 62 0f 00 0e 43 81 0f c2 00");
}
