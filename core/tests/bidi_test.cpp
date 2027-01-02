// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the order, the shapes and the keyboard for Arabic and Hebrew.
#include "openpcomm/bidi.h"

#include <random>

#include "host_script.h"
#include "openpcomm/print_layout.h"
#include "openpcomm/session3270.h"
#include "openpcomm/session5250.h"
#include "openpcomm/utf8.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

constexpr Session::Clock::time_point kStart{};

/// Return text as UTF-8 for a message of a test.
std::string utf8(std::u32string_view text) {
  std::string out;
  for (const char32_t character : text) {
    append_utf8(out, character);
  }
  return out;
}

/// Return the columns of a text on a screen.
std::string left(std::u32string_view text) { return utf8(change_order(text, false)); }
std::string right(std::u32string_view text) { return utf8(change_order(text, true)); }

/// A 3270 session that shows a screen with Arabic or Hebrew.
struct BidiTest {
  Session3270 session;

  /// @param code_page  The host code page.
  /// @param screen     The data of the Write command, without the end of record.
  BidiTest(int code_page, const std::string& screen) : session(options_for(code_page)) {
    session.connected(kStart);
    session.receive(bytes("IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL "
                          "END-OF-RECORD IAC DO BINARY IAC WILL BINARY"),
                    kStart);
    session.receive(bytes(screen + " IAC EOR"), kStart);
    session.take_output();
  }
  static Session3270::Options options_for(int code_page) {
    Session3270::Options out;
    out.terminal.codepage = CodePage::find(code_page);
    return out;
  }
  void type(std::u32string_view text) {
    for (const char32_t character : text) {
      session.type(character);
    }
  }
  /// Return the host codes of some positions.
  std::string codes(int first, int count) const {
    const Bytes all = session.fields()->codes();
    return test::words(ByteView(all).subspan(static_cast<std::size_t>(first), static_cast<std::size_t>(count)));
  }
  int cursor() const { return session.screen().cursor(); }
};

/// An input field of 10 positions after position 0, and one of 5 positions
/// after position 20.
constexpr const char* kFields = "f5 c3 11 40 40 1d 40 13 11 40 4b 1d 60 11 40 d4 1d 40 11 40 5a 1d 60";

}  // namespace

TEST(bidi_order_from_left) {
  CHECK_EQ(left(U"abc 12"), "abc 12");
  CHECK_EQ(left(U"אבג"), utf8(U"גבא"));
  CHECK_EQ(left(U"abc אב 12"), utf8(U"abc 12 בא"));
  CHECK_EQ(left(U"אב 1.5"), utf8(U"1.5 בא"));
  // A sign between two words of one direction is a part of them.
  CHECK_EQ(left(U"אב (גד) x"), utf8(U"(דג) בא x"));
}

TEST(bidi_order_from_right) {
  // The first character is at the right edge of the screen.
  CHECK_EQ(right(U"אבג"), utf8(U"אבג"));
  CHECK_EQ(right(U"אב 12 ג"), utf8(U"אב 21 ג"));
  // The view shows each sign in its other form, thus the signs around a Latin
  // word change two times.
  CHECK_EQ(right(U"אב Ab (c) ג"), utf8(U"אב (c) bA ג"));
  // The same change gives the order of the reader.
  for (const std::u32string_view text : {U"אב 12 ג", U"אב ab ג", U"12 אב"}) {
    CHECK_EQ(right(change_order(text, true)), utf8(text));
  }
}

TEST(arabic_shapes) {
  // Each letter of this word joins: Seen, Lam with Alef, Meem.
  CHECK_EQ(utf8(shape_arabic(U"\u0633\u0644\u0627\u0645")), utf8(U"\ufeb3\ufefc\ufee1"));
  CHECK_EQ(utf8(shape_arabic(U"\u0628\u0628\u0628")), utf8(U"\ufe91\ufe92\ufe90"));
  // Dal does not join with the next letter, and a space stops all letters.
  CHECK_EQ(utf8(shape_arabic(U"\u062f\u0628 \u0628")), utf8(U"\ufea9\ufe8f \ufe8f"));
  CHECK_EQ(utf8(shape_arabic(U"\u0628\u0651\u0628")), utf8(U"\ufe91\ufe7d\ufe90"));
  CHECK_EQ(utf8(remove_shapes(U"\ufeb3\ufefc\ufee1\ufe7d")), utf8(U"\u0633\u0644\u0627\u0645\u0651"));
  // All letters have their shapes in the order of Unicode.
  for (char32_t letter = 0x621; letter <= 0x64a; ++letter) {
    CHECK_EQ(utf8(remove_shapes(shape_arabic(std::u32string(3, letter)))), utf8(std::u32string(3, letter)));
  }
}

TEST(bidi_code_pages) {
  const CodePage& arabic = *CodePage::find(420);
  CHECK(arabic.right_to_left());
  CHECK(CodePage::find(424)->right_to_left() && CodePage::find(803)->right_to_left());
  CHECK(!CodePage::find(37)->right_to_left() && !CodePage::find(875)->right_to_left());
  CHECK_EQ(arabic.charset_id(), 0x00eb01a4u);
  CHECK_EQ(+arabic.from_unicode(0x627).value_or(0), 0x56);
  // The page has one code for the initial and the medial shape of Beh, and one
  // for the isolated and the final shape.
  CHECK_EQ(+arabic.from_shape(0xfe92).value_or(0), 0x59);
  CHECK_EQ(+arabic.from_shape(0xfe90).value_or(0), 0x58);
  CHECK_EQ(+CodePage::find(16804)->from_unicode(0x20ac).value_or(0), 0xfa);
  CHECK_EQ(+CodePage::find(12712)->from_unicode(0x20aa).value_or(0), 0x9e);
}

TEST(type_hebrew_from_left_to_right_screen) {
  BidiTest t(424, kFields);
  t.type(U"a \u05e9\u05dc");
  CHECK_EQ(t.codes(1, 6), "81 40 54 69 00 00");
  CHECK_EQ(t.cursor(), 3);
  t.type(U"\u05d5\u05dd");
  CHECK_EQ(t.codes(1, 7), "81 40 55 46 54 69 00");
  // A number after the word is at its left, and its digits are in order.
  t.type(U" 12");
  CHECK_EQ(t.codes(1, 10), "81 40 f1 f2 40 55 46 54 69 00");
  t.session.key(Key::Backspace);
  CHECK_EQ(t.codes(1, 10), "81 40 f1 40 55 46 54 69 00 00");
  t.type(U"3");
  CHECK_EQ(t.codes(1, 10), "81 40 f1 f3 40 55 46 54 69 00");
  // A copy has the usual order. The columns cannot tell if the number was
  // before the word, and a copy reads from the left.
  CHECK_EQ(t.session.screen().text({0, 1, 1, 10}), utf8(U"a 13 שלום"));
  // At the end of the field the cursor leaves it, as usual.
  t.type(U"4");
  CHECK_EQ(t.codes(1, 10), "81 40 f1 f3 f4 40 55 46 54 69");
  CHECK_EQ(t.cursor(), 12);
}

TEST(type_hebrew_after_the_cursor_moved) {
  BidiTest t(424, kFields);
  t.type(U"\u05d0\u05d1");
  t.session.point(4);
  t.type(U"\u05d2\u05d3");
  CHECK_EQ(t.codes(1, 5), "42 41 00 44 43");
  // With Insert, the word moves the characters after it.
  t.session.point(1);
  t.session.key(Key::Insert);
  t.type(U"\u05d4\u05d5");
  CHECK_EQ(t.codes(1, 7), "46 45 42 41 44 43 00");
  // A protected position shows the usual error, and the text stays.
  t.session.point(12);
  t.type(U"\u05d0");
  CHECK(t.session.info().inhibit == Inhibit::ProtectedField);
}

TEST(type_arabic) {
  BidiTest t(420, kFields);
  t.type(U"\u0633");
  CHECK_EQ(t.codes(1, 2), "77 00");
  t.type(U"\u0644");
  CHECK_EQ(t.codes(1, 3), "b1 78 00");
  // Lam and Alef become one character.
  t.type(U"\u0627");
  CHECK_EQ(t.codes(1, 3), "b9 78 00");
  t.type(U"\u0645");
  CHECK_EQ(t.codes(1, 4), "bb b9 78 00");
  t.session.key(Key::Backspace);
  t.session.key(Key::Backspace);
  CHECK_EQ(t.codes(1, 3), "b1 78 00");
  t.type(U"\u0627\u0645");
  CHECK_EQ(t.session.screen().text({0, 1, 1, 10}), utf8(U"سلام"));
}

TEST(reverse_the_screen) {
  BidiTest t(424, kFields);
  t.session.key(Key::ScreenReverse);
  CHECK(t.session.screen().right_to_left());
  t.type(U"\u05e9\u05dc (12");
  CHECK_EQ(t.codes(1, 7), "69 54 40 4d f2 f1 00");
  CHECK_EQ(t.session.screen().text({0, 1, 1, 10}), utf8(U"של (12"));
  // The view shows a mirror image, and the signs have their other form.
  ScreenImage image;
  image.update(t.session.screen());
  CHECK_EQ(utf8(std::u32string(1, image.at(0, 78).character)), utf8(U"ש"));
  CHECK_EQ(utf8(std::u32string(1, image.at(0, 75).character)), ")");
  CHECK_EQ(t.session.screen().shown(1), 78);
  CHECK(t.session.screen().shown(Block{0, 1, 1, 10}) == (Block{0, 69, 1, 10}));
  const PrintScreen paper(t.session.screen(), {0, 0, 1, 10}, PrintScreen::Palette{});
  CHECK_EQ(utf8(paper.lines({}).front().runs.front().text), utf8(U"   12) לש "));
  // The arrows go to the side that the user sees.
  t.session.point(3);
  t.session.key(Key::Left);
  CHECK_EQ(t.cursor(), 4);
  t.session.key(Key::ScreenReverse);
  t.session.key(Key::Left);
  CHECK_EQ(t.cursor(), 3);
}

TEST(cursor_stays_after_an_error) {
  // The field is for numbers only.
  BidiTest t(424, "f5 c3 11 40 40 1d 50 13 11 40 4b 1d 60");
  t.session.key(Key::ScreenReverse);
  t.type(U"1");
  const int cursor = t.cursor();
  t.type(U"\u05d8");
  CHECK(t.session.info().inhibit == Inhibit::NumericOnly);
  CHECK_EQ(t.cursor(), cursor);
  CHECK_EQ(t.codes(1, 2), "f1 00");
}

TEST(reverse_a_field) {
  BidiTest t(424, kFields);
  t.session.key(Key::FieldReverse);
  CHECK_EQ(t.cursor(), 10);
  t.type(U"\u05d0\u05d1 12(");
  CHECK_EQ(t.codes(1, 10), "00 00 00 00 5d f1 f2 40 42 41");
  t.session.key(Key::Backspace);
  t.session.key(Key::Tab);
  CHECK_EQ(t.cursor(), 21);
  t.type(U"x");
  CHECK_EQ(t.codes(21, 2), "a7 00");
}

TEST(paste_hebrew) {
  BidiTest t(424, kFields);
  CHECK_EQ(t.session.paste(utf8(U"אב 12")), 7u);
  CHECK_EQ(t.codes(1, 6), "f1 f2 40 42 41 00");
  t.session.undo();
  CHECK_EQ(t.codes(1, 6), "00 00 00 00 00 00");
  // Only ten characters go into the field.
  t.session.point(1);
  CHECK_EQ(t.session.paste(utf8(U"abcdefghijאב"), {.stop_at_protected = true}), 10u);
}

TEST(screen_shows_the_arabic_shapes) {
  BidiTest t(420, kFields);
  t.type(U"\u0628\u0628\u0628");
  CHECK_EQ(t.codes(1, 3), "58 59 59");
  ScreenImage image;
  const auto shown = [&] {
    image.update(t.session.screen());
    std::u32string out;
    for (int column = 0; column < 80; ++column) {
      if (image.at(0, column).character != U' ') {
        out.push_back(image.at(0, column).character);
      }
    }
    return utf8(out);
  };
  CHECK_EQ(shown(), utf8(U"\ufe90\ufe92\ufe91"));
  t.session.key(Key::ScreenReverse);
  CHECK_EQ(shown(), utf8(U"\ufe92\ufe91\ufe8f"));
}

TEST(host_selects_the_direction) {
  Session5250::Options options;
  options.terminal.codepage = CodePage::find(424);
  Session5250 session(options);
  session.connected(kStart);
  session.receive(bytes("IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL END-OF-RECORD "
                        "IAC DO BINARY IAC WILL BINARY"),
                  kStart);
  // A Write to Display with Start of Header and one input field with 10
  // positions at row 2, column 3.
  const auto send = [&session](const std::string& flags) {
    const std::string data = "04 40 04 11 00 08 01 04 " + flags +
                             " 00 00 00 11 02 02 1d 40 00 20 00 0a 11 03 02 1d 40 00 20 00 0a 13 02 03 04 52 00 00";
    const Bytes body = bytes(data);
    Bytes record = bytes("00 00 12 a0 00 00 04 00 00 03");
    record[1] = static_cast<std::uint8_t>(record.size() + body.size());
    record.insert(record.end(), body.begin(), body.end());
    const Bytes end = bytes("IAC EOR");
    record.insert(record.end(), end.begin(), end.end());
    session.receive(record, kStart);
  };
  const auto codes = [&session](int first) {
    return test::words(ByteView(session.fields()->codes()).subspan(static_cast<std::size_t>(first), 10));
  };
  // Automatic screen reverse.
  send("20");
  CHECK(session.screen().right_to_left());
  CHECK_EQ(session.screen().cursor(), 82);
  // The cursor goes from right to left on a usual screen.
  send("80");
  CHECK(!session.screen().right_to_left());
  session.point(91);
  session.type(U'\u05d0');
  session.type(U'\u05d1');
  CHECK_EQ(codes(82), "00 00 00 00 00 00 00 00 42 41");
  CHECK_EQ(session.screen().cursor(), 89);
  session.key(Key::Tab);
  CHECK_EQ(session.screen().cursor(), 171);
  send("00");
  session.type(U'1');
  CHECK_EQ(codes(82), "f1 00 00 00 00 00 00 00 00 00");
}

TEST(random_keys_keep_the_labels) {
  BidiTest t(420, kFields);
  constexpr std::u32string_view kLetters = U"\u0628\u0644\u0627\u0645\u0651\u0640 ab12.,()";
  constexpr Key kKeys[] = {Key::Backspace, Key::Delete, Key::Left, Key::Right, Key::Tab, Key::BackTab,
                           Key::Insert, Key::FieldReverse, Key::ScreenReverse, Key::EraseEndOfField, Key::EndOfField};
  std::mt19937 random(1);
  for (int count = 0; count < 20000; ++count) {
    const auto number = random() % 30;
    if (number < std::size(kKeys)) {
      t.session.key(kKeys[number]);
    } else {
      t.session.type(kLetters[random() % kLetters.size()]);
    }
    t.session.key(Key::Reset);
    const Bytes codes = t.session.fields()->codes();
    for (int position = 0; position < t.session.screen().size(); ++position) {
      const bool input = (position >= 1 && position <= 10) || (position >= 21 && position <= 25);
      if (!input && !t.session.fields()->is_attribute(position)) {
        CHECK_EQ(+codes[position], 0);
      }
    }
  }
}
