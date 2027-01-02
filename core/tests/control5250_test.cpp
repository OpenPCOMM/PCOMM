// SPDX-License-Identifier: AGPL-3.0-only
// Tests for the enhanced 5250 interface: windows, selection fields, scroll
// bars and the buttons of the mouse. The bytes are from the IBM 5494 Remote
// Control Unit Functions Reference (SC30-3533), chapter 12.
#include <algorithm>

#include "terminal5250_tester.h"

using namespace openpcomm;
using test::bytes;
using test::Tester5250;
using Action = MouseEvent::Action;
using Button = MouseEvent::Button;

namespace {

const std::string kNewScreen = "04 40 04 11 00 08 ";
const std::string kReadModified = " 04 52 00 00";

/// Write bytes in the notation of the scripts.
std::string hex(const Bytes& data) {
  std::string out;
  char text[4];
  for (const std::uint8_t byte : data) {
    std::snprintf(text, sizeof text, "%02X ", byte);
    out += text;
  }
  return out;
}

/// Make a minor structure: its length, then the data.
std::string minor(const std::string& data) {
  Bytes out = bytes("00 " + data);
  out[0] = static_cast<std::uint8_t>(out.size());
  return " " + hex(out);
}

/// Make a Write to Display Structured Field order with an address.
/// @param address  The row and the column.
/// @param data     The class, the type and all other data.
std::string field(const std::string& address, const std::string& data) {
  Bytes out = bytes("00 00 D9 " + data);
  out[1] = static_cast<std::uint8_t>(out.size());
  return " 11 " + address + " 15 " + hex(out);
}

/// Make a choice that is for a display with pictures.
/// @param text   The text.
/// @param flags  The first two flags.
/// @param extra  The mnemonic and the code for the host.
std::string choice(const std::string& text, const std::string& flags = "00 00", const std::string& extra = "") {
  return minor("10 " + flags + " 80 " + extra + " \"" + text + "\"");
}

}  // namespace

// ---------------------------------------------------------------------------
// Windows

TEST(window_5250) {
  Tester5250 t;
  // A window with 2 rows and 5 columns. The border is 6 columns wider.
  CHECK_EQ(t.host(kNewScreen + "02 06 50 \"X\"" + field("02 03", "51 00 00 00 02 05" + minor("10 00 00 00 00 \"Hi\""))), Bytes{});
  CHECK_EQ(t.text(2, 1, 14), "XX ┌──Hi───┐ X");
  CHECK_EQ(t.text(3, 1, 14), "XX │       │ X");
  CHECK_EQ(t.text(4, 1, 14), "XX │       │ X");
  CHECK_EQ(t.text(5, 1, 14), "XX └───────┘ X");
  CHECK_EQ(t.text(6, 1, 14), "XXXXXXXXXXXXXX");
  // The host sees normal characters.
  const Bytes screen = t.host("04 62");
  CHECK_EQ(screen[80 + 3], 0x4b);
  CHECK_EQ(screen[160 + 3], 0x7a);
  CHECK(t.cells()[80 + 3].foreground == Color::Blue);
  CHECK(t.cells()[80 + 13].foreground == Color::Green);
}

TEST(window_with_own_border_5250) {
  Tester5250 t;
  t.host(kNewScreen + field("02 03", "51 00 00 00 01 03" + minor("01 80 28 28 \"123456789\"") +
                                         minor("10 00 00 22 22 \"Title\"")));
  CHECK_EQ(t.text(2, 4, 7), "1 Tit 3");
  CHECK_EQ(t.text(3, 4, 7), "4     5");
  CHECK_EQ(t.text(4, 4, 7), "6777778");
  CHECK(t.cells()[80 + 3].foreground == Color::Red);
  CHECK(t.cells()[80 + 6].foreground == Color::White);
  CHECK(t.cells()[80 + 9].foreground == Color::Red);
}

TEST(pull_down_window_5250) {
  Tester5250 t;
  t.host(kNewScreen + "\"Menu bar\"" + field("01 01", "51 40 00 00 01 05"));
  CHECK_EQ(t.text(1, 1, 11), "M┌nu bar ┐ ");
  CHECK_EQ(t.text(2, 1, 11), " │       │ ");
}

TEST(window_restricts_cursor_5250) {
  Tester5250 t;
  const std::string window = field("02 03", "51 80 00 00 02 05");
  t.host(kNewScreen + window + "14 03 06");
  t.press(Key::Left);
  CHECK_EQ(t.cursor(), "4,10");
  t.press(Key::Right);
  CHECK_EQ(t.cursor(), "3,6");
  t.press(Key::Up);
  CHECK_EQ(t.cursor(), "4,6");
  t.press(Key::Down);
  CHECK_EQ(t.cursor(), "3,6");
  // The host releases the cursor in three ways.
  for (const std::string& release : {field("02 03", "52 00 00"), field("02 03", "59 00 00 00 00"), field("01 01", "5F 00 00 00 00")}) {
    t.host(kNewScreen + window + "14 03 06");
    t.host("04 11 00 00" + release);
    t.press(Key::Left);
    CHECK_EQ(t.cursor(), "3,5");
  }
}

TEST(wrong_windows_5250) {
  Tester5250 t;
  const auto code = [&t](const std::string& address, const std::string& data) {
    const Bytes reply = t.host("04 40 04 11 00 00" + field(address, data));
    return reply.size() == 4 ? reply[3] : 0;
  };
  CHECK_EQ(code("01 01", "51 00 00 00 16 4A"), 0);
  CHECK_EQ(code("01 01", "51 00 00 00 17 4A"), 0x12);
  CHECK_EQ(code("01 01", "51 00 00 00 16 4B"), 0x12);
  CHECK_EQ(code("01 01", "51 00 00 00 00 05"), 0x12);
  CHECK_EQ(code("01 01", "51 00 00 00 05"), 0x10);
  CHECK_EQ(code("01 01", "51 00 00 00 05 05 09 10 00"), 0x13);
  CHECK_EQ(code("01 01", "5A 00 00"), 0x11);
  CHECK_EQ(t.host("04 11 00 00 15 00 05 D8 51 00"), bytes("10 05 01 11"));
  CHECK_EQ(t.host("04 11 00 00 15 00 03 D9"), bytes("10 05 01 10"));
}

// ---------------------------------------------------------------------------
// Selection fields

TEST(menu_bar_5250) {
  Tester5250 t;
  // Three choices. The text has a maximum of 6 characters, and two nulls
  // are between the choices. A key with each choice's own code.
  const std::string menu =
      kNewScreen + field("01 01", "50 06 00 00 01 F1 00 00 00 00 06 01 03 02 00 00 00" +
                                      choice("File", "0C 00", "00 71") + choice("Edit", "0C 00", "00 72") +
                                      choice("Help", "8C 00", "00 73") + minor("09 00 01 14 00 00 00")) +
      kReadModified;
  CHECK_EQ(t.host(menu), Bytes{});
  CHECK_EQ(t.text(1, 1, 24), " File    Edit    Help   ");
  std::string bar;
  for (int i = 0; i < 18; ++i) {
    bar += "─";
  }
  CHECK_EQ(t.text(2, 1, 21), " " + bar + "  ");
  CHECK_EQ(t.cursor(), "1,2");
  CHECK(t.cells()[1].underline);
  CHECK(!t.cells()[2].underline);
  CHECK(t.cells()[1].reverse);
  CHECK(!t.cells()[9].reverse);
  t.press(Key::Right);
  CHECK_EQ(t.cursor(), "1,10");
  CHECK(!t.cells()[2].reverse);
  CHECK(t.cells()[10].reverse);
  // Each way to select a choice sends the data.
  CHECK_EQ(t.press(Key::Enter), bytes("01 0A F1 11 01 02 00 21"));
  t.host(menu);
  t.type("e");
  CHECK_EQ(t.reply(), bytes("01 0A F1 11 01 02 00 21"));
  t.host(menu);
  CHECK_EQ(t.mouse(1, 11), bytes("01 0A F1 11 01 02 00 21"));
  t.host(menu);
  CHECK_EQ(t.mouse(1, 19), Bytes{});
  CHECK_EQ(t.terminal.error_code(), 84);
}

TEST(menu_bar_with_own_codes_5250) {
  Tester5250 t;
  t.host(kNewScreen +
         field("01 01", "50 02 00 00 01 F1 00 00 00 00 06 01 03 02 00 00 00" + choice("File", "04 00", "71") +
                            choice("Edit", "24 00", "72")) +
         kReadModified);
  // The second choice starts a new row.
  CHECK_EQ(t.text(2, 2, 4), "Edit");
  t.press(Key::Down);
  CHECK_EQ(t.cursor(), "2,2");
  CHECK_EQ(t.press(Key::Enter), bytes("02 02 72 11 01 02 00 21"));
}

TEST(single_choice_field_5250) {
  Tester5250 t;
  const std::string screen = kNewScreen + field("05 04", "50 00 08 00 11 07 00 00 00 00 05 03 01 00 00 00 00" +
                                                             choice("One") + choice("Two", "40 00") + choice("Three")) +
                             "11 0A 01 1D 40 00 20 00 05" + kReadModified;
  CHECK_EQ(t.host(screen), Bytes{});
  CHECK_EQ(t.text(5, 1, 11), "  ○ One    ");
  CHECK_EQ(t.text(6, 1, 11), "  ● Two    ");
  CHECK_EQ(t.cursor(), "5,5");
  t.press(Key::Down);
  t.press(Key::Down);
  CHECK_EQ(t.cursor(), "7,5");
  t.type(" ");
  CHECK_EQ(t.text(6, 3, 1), "○");
  CHECK_EQ(t.text(7, 3, 1), "●");
  // The tab key moves in the field, and then it leaves the field.
  t.press(Key::BackTab);
  CHECK_EQ(t.cursor(), "6,5");
  t.press(Key::Tab);
  t.press(Key::Tab);
  CHECK_EQ(t.cursor(), "10,2");
  t.press(Key::BackTab);
  CHECK_EQ(t.cursor(), "7,5");
  CHECK_EQ(t.press(Key::Enter), bytes("07 05 F1 11 05 05 00 22"));
  // The user can select nothing.
  t.host(screen);
  t.press(Key::Down);
  t.type(" ");
  CHECK_EQ(t.press(Key::Enter), bytes("06 05 F1 11 05 05 00 00"));
}

TEST(word_key_enters_control_5250) {
  Tester5250 t;
  t.host(kNewScreen + field("05 04", "50 00 08 00 11 07 00 00 00 00 05 03 01 00 00 00 00" + choice("One") + choice("Two")));
  t.terminal.screen().set_cursor(0);
  t.press(Key::Right);
  CHECK(!t.cells()[4 * 80 + 4].reverse);
  // The first word is the button. The second one is the text.
  t.press(Key::NextWord);
  t.press(Key::NextWord);
  CHECK_EQ(t.cursor(), "5,5");
  CHECK(t.cells()[4 * 80 + 4].reverse);
}

TEST(multiple_choice_field_5250) {
  Tester5250 t;
  const std::string screen = kNewScreen + field("05 04", "50 00 04 00 12 01 00 00 00 00 05 02 02 01 00 \"X\" 00" +
                                                             choice("One", "08 00", "00") + choice("Two", "08 00", "00") +
                                                             choice("Three", "48 00", "01")) + kReadModified;
  CHECK_EQ(t.host(screen), Bytes{});
  CHECK_EQ(t.text(5, 1, 22), "  □ One     □ Two     ");
  CHECK_EQ(t.text(6, 1, 22), "  ■ Three             ");
  // The arrow keys stay in the field.
  t.press(Key::Left);
  CHECK_EQ(t.cursor(), "5,15");
  t.press(Key::Right);
  CHECK_EQ(t.cursor(), "5,5");
  t.type("x");
  t.type("t");
  CHECK_EQ(t.press(Key::Enter), bytes("05 0F F1 11 05 05 F1 F1 F1 00"));
  // A blank removes the mark, and so does the Delete key.
  t.host(screen);
  t.type("/");
  t.type(" ");
  t.mouse(6, 7);
  CHECK_EQ(t.press(Key::Enter), bytes("06 05 F1 11 05 05 00 00 00 00"));
  // Erase Input removes all marks.
  t.host(screen);
  t.type("/");
  t.press(Key::EraseInput);
  CHECK_EQ(t.text(6, 3, 1), "□");
}

TEST(push_buttons_5250) {
  Tester5250 t;
  const std::string screen = kNewScreen + field("05 04", "50 06 00 80 41 21 00 00 00 00 08 01 02 01 00 00 00" +
                                                             choice("OK", "44 00", "71") + choice("Cancel", "04 00", "6C")) +
                             kReadModified;
  CHECK_EQ(t.host(screen), Bytes{});
  CHECK_EQ(t.text(5, 4, 15), " [OK]   [Cancel");
  CHECK_EQ(t.mouse(5, 13), bytes("05 0C F1 11 05 05 00 21"));
  // The next write removes the mark.
  t.host("04 11 00 08" + kReadModified);
  CHECK_EQ(t.press(Key::Pf1), bytes("05 05 31 11 05 05 00 00"));
}

TEST(selection_field_colors_5250) {
  Tester5250 t;
  t.host(kNewScreen + field("05 04", "50 00 00 00 11 F7 00 00 00 00 05 03 01 00 00 00 00" +
                                         minor("01 80 21 29 21 29 21 29 20 2A 20 2A 20 3A 20 20 20 20") + choice("One") +
                                         choice("Two", "40 00") + choice("Three", "80 00")));
  const auto cells = t.cells();
  const auto at = [&](int row) { return cells[t.terminal.screen().position_of(row, 5)]; };
  CHECK(at(5).foreground == Color::Red && at(5).reverse);
  CHECK(at(6).foreground == Color::Red);
  CHECK(at(7).foreground == Color::Blue);
}

TEST(selection_list_5250) {
  Tester5250 t;
  const std::string list = kNewScreen + field("05 04", "50 00 80 00 21 F7 00 00 00 00 05 05 01 00 00 00 00 00 00 00 14 00 00 00 05" +
                                                           choice("One", "00 40") + choice("Two") + choice("Three") +
                                                           choice("Four") + choice("Five", "00 20")) + kReadModified;
  CHECK_EQ(t.host(list), Bytes{});
  CHECK_EQ(t.text(5, 5, 9), "One   ▲  ");
  CHECK_EQ(t.text(9, 5, 9), "Five  ▼  ");
  // The keys at the edges of the list.
  CHECK_EQ(t.press(Key::Up), bytes("05 05 F4"));
  t.host(list + "");
  t.terminal.screen().set_cursor(8 * 80 + 4);
  CHECK_EQ(t.press(Key::Down), bytes("09 05 F5"));
  // The arrow of the scroll bar asks for one row.
  t.host(list);
  CHECK_EQ(t.mouse(9, 11), bytes("05 05 F5 11 05 05 00 00 00 00 00 01"));
  // The space below the slider asks for a page.
  t.host(list);
  CHECK_EQ(t.mouse(8, 11), bytes("05 05 F5 11 05 05 00 00 00 00 00 00"));
}

TEST(wrong_selection_fields_5250) {
  const auto code = [](const std::string& address, const std::string& data) {
    Tester5250 t;
    const Bytes reply = t.host(kNewScreen + field(address, "50 " + data));
    return reply.size() == 4 ? reply[3] : 0;
  };
  const std::string one = choice("One"), on = choice("One", "40 00");
  const auto type = [](const std::string& kind) { return "00 00 00 " + kind + " 00 00 00 00 05 01 01 00 00 00 00"; };
  CHECK_EQ(code("05 04", type("11 F7") + one), 0);
  CHECK_EQ(code("05 04", type("11 F7")), 0x10);
  CHECK_EQ(code("05 04", type("13 F7") + one), 0x12);
  CHECK_EQ(code("05 04", type("01 07") + one), 0x12);
  CHECK_EQ(code("05 04", type("41 07") + one), 0x12);
  CHECK_EQ(code("05 04", type("11 27") + one), 0x12);
  CHECK_EQ(code("05 04", type("11 F7") + choice("One", "00 80")), 0x3a);
  CHECK_EQ(code("05 4E", type("11 F7") + one), 0x3b);
  CHECK_EQ(code("05 04", type("11 F7") + one + one), 0x3c);
  CHECK_EQ(code("05 04", "00 00 00 11 F7 00 00 00 00 05 02 01 00 00 00 00" + on + on), 0x3d);
  CHECK_EQ(code("05 04", "00 80 00 11 F7 00 00 00 00 05 02 01 00 00 00 00 00 00 00 05 00 00 00 00" + one), 0x39);
  CHECK_EQ(code("05 04", type("11 F7") + " 03 10 00"), 0x13);
  // The scroll bar of a list must be on the screen.
  const std::string list = "00 80 00 21 F7 00 00 00 00 05 05 01 00 00 00 00 00 00 00 14 00 00 00 05";
  CHECK_EQ(code("14 04", list + one), 0);
  CHECK_EQ(code("15 04", list + one), 0x38);
  CHECK_EQ(code("05 4A", list + one), 0x38);
  // This field is for a display without a mouse.
  CHECK_EQ(code("05 04", "40 00 00 13 F7 00 00 00 00 05 01 01 00 00 00 00" + one), 0);
}

TEST(pull_down_cancel_5250) {
  Tester5250 t;
  t.host(kNewScreen + field("05 04", "50 04 00 00 31 F7 00 00 00 00 05 01 01 00 00 00 6C" + choice("One")) + kReadModified);
  CHECK_EQ(t.mouse(10, 10), bytes("0A 0A 6C"));
}

// ---------------------------------------------------------------------------
// Scroll bars

TEST(vertical_scroll_bar_5250) {
  Tester5250 t;
  // The data has 100 rows. The display has 10 rows, and 50 rows are above.
  const std::string bar = kNewScreen + field("02 46", "53 40 00 00 00 00 64 00 00 00 32 0A") + kReadModified;
  CHECK_EQ(t.host(bar), Bytes{});
  CHECK_EQ(t.text(2, 70, 3), " ▲ ");
  CHECK_EQ(t.text(11, 70, 3), " ▼ ");
  std::string shaft;
  for (int row = 3; row <= 10; ++row) {
    shaft += t.text(row, 71, 1);
  }
  CHECK_EQ(shaft, "░░░█░░░░");
  struct Case {
    int row;
    const char* reply;
  };
  for (const Case& c : {Case{2, "02 47 F4 11 02 46 00 00 00 01"}, Case{11, "0B 47 F5 11 02 46 00 00 00 01"},
                        Case{4, "04 47 F4 11 02 46 00 00 00 00"}, Case{9, "09 47 F5 11 02 46 00 00 00 00"}, Case{6, ""}}) {
    t.host(bar);
    CHECK_EQ(t.mouse(c.row, 71), bytes(c.reply));
  }
  // Move the slider from the middle to the end and to the start.
  t.host(bar);
  t.mouse(6, 71);
  CHECK_EQ(t.mouse(10, 71, Action::Release), bytes("06 47 F5 11 02 46 00 00 00 28"));
  t.host(bar);
  t.mouse(6, 71);
  CHECK_EQ(t.mouse(1, 71, Action::Release), bytes("06 47 F4 11 02 46 00 00 00 32"));
  // The cursor does not stop in a scroll bar.
  t.host(bar);
  t.press(Key::Tab);
  CHECK_EQ(t.cursor(), "1,1");
}

TEST(horizontal_scroll_bar_5250) {
  Tester5250 t;
  const std::string bar = kNewScreen + field("05 04", "53 80 00 00 00 00 0E 00 00 00 00 09") + kReadModified;
  CHECK_EQ(t.host(bar), Bytes{});
  // 9 of 14 columns are on the display: 3 of 5 positions.
  CHECK_EQ(t.text(5, 4, 9), " ◄███░░► ");
  CHECK_EQ(t.mouse(5, 11), bytes("01 01 DA 11 05 04 00 00 00 01"));
  t.host(bar);
  CHECK_EQ(t.mouse(5, 5), Bytes{});
}

TEST(wrong_scroll_bars_5250) {
  const auto code = [](const std::string& address, const std::string& data) {
    Tester5250 t;
    const Bytes reply = t.host(kNewScreen + field(address, "53 " + data));
    return reply.size() == 4 ? reply[3] : 0;
  };
  CHECK_EQ(code("02 46", "00 00 00 00 00 64 00 00 00 5A 0A"), 0);
  CHECK_EQ(code("02 46", "00 00 00 00 00 64 00 00 00 5B 0A"), 0x39);
  CHECK_EQ(code("02 46", "00 00 00 00 00 64 00 00 00 00 02"), 0x39);
  CHECK_EQ(code("02 46", "80 00 00 00 00 64 00 00 00 00 06"), 0x39);
  CHECK_EQ(code("02 4F", "00 00 00 00 00 64 00 00 00 00 0A"), 0x38);
  CHECK_EQ(code("10 46", "00 00 00 00 00 64 00 00 00 00 0A"), 0x38);
  CHECK_EQ(code("02 4A", "80 00 00 00 00 64 00 00 00 00 08"), 0x38);
  CHECK_EQ(code("02 46", "00 00 00 00 00 64 00 00 00 00"), 0x10);
}

TEST(save_controls_5250) {
  Tester5250 t;
  t.host(kNewScreen + field("05 04", "50 00 08 00 11 07 00 00 00 00 05 03 01 00 00 00 00" + choice("One") + choice("Two")) +
         field("02 46", "53 40 00 00 00 00 64 00 00 00 32 0A") + field("10 03", "51 00 00 00 02 05") + kReadModified);
  t.type(" ");
  const auto cells = t.cells();
  const Bytes saved = t.host("04 02");
  t.host(kNewScreen + "\"Other\"");
  CHECK_EQ(t.receive(saved), Bytes{});
  CHECK(t.cells() == cells);
  CHECK_EQ(t.press(Key::Enter), bytes("05 05 F1 11 05 05 00 20"));
  for (std::size_t length = 2; length < saved.size(); ++length) {
    Tester5250 other;
    CHECK_EQ(other.receive(Bytes(saved.begin(), saved.begin() + static_cast<std::ptrdiff_t>(length))).size(), 4u);
  }
}

TEST(saved_control_for_other_screen_5250) {
  // A saved control with a larger screen could write after the end of this
  // screen.
  Tester5250 t;
  t.host(kNewScreen + field("02 46", "53 40 00 00 00 00 64 00 00 00 32 0A") + kReadModified);
  Bytes saved = t.host("04 02");
  // The first size after the header is the one of the screen. The last one is
  // the one of the control.
  constexpr std::ptrdiff_t kSizeAt = 5, kSizeLength = 8;
  const Bytes size(saved.begin() + kSizeAt, saved.begin() + kSizeAt + kSizeLength);
  const auto place = std::ranges::find_end(saved, size).begin();
  CHECK(place != saved.begin() + kSizeAt);
  // Change the 24 rows to 124 rows.
  *std::ranges::find(place, saved.end(), 24) = 124;
  CHECK_EQ(t.receive(saved), bytes("10 05 01 27"));
  t.mouse(2, 71);
  CHECK(!t.cells().empty());
}

// ---------------------------------------------------------------------------
// The mouse

TEST(mouse_moves_cursor_5250) {
  Tester5250 t;
  t.host(kNewScreen + "1D 40 00 8A 71 20 00 05 11 02 01 1D 46 00 81 02 22 00 08 \"? * Item\"" + kReadModified);
  t.mouse(10, 20);
  CHECK_EQ(t.cursor(), "10,20");
  CHECK_EQ(t.mouse(1, 3), bytes("01 03 71"));
  t.host(kNewScreen + "11 02 01 1D 46 00 81 02 22 00 08 \"? * Item\"" + kReadModified);
  t.mouse(2, 3);
  CHECK_EQ(t.text(2, 2, 1), ">");
  // A press on the error line removes it.
  t.terminal.screen().set_cursor(0);
  t.type("A");
  CHECK(t.terminal.has_error());
  t.mouse(5, 5);
  CHECK(t.terminal.has_error());
  t.mouse(24, 5);
  CHECK(!t.terminal.has_error());
}

TEST(mouse_buttons_5250) {
  Tester5250 t;
  // The right button, the right button two times while the keyboard is
  // locked, and Shift with the left button pressed and then released.
  const std::string screen =
      kNewScreen + field("01 01", "55 00 00 00 40 04 00 71 60 06 00 74 C0 0A 0B 72") + "1D 48 00 20 00 01 \"A\"" + kReadModified;
  CHECK_EQ(t.host(screen), Bytes{});
  CHECK_EQ(t.mouse(7, 9, Action::Press, Button::Right), bytes("07 09 71 11 01 02 \"A\""));
  CHECK_EQ(t.mouse(7, 10, Action::DoubleClick, Button::Right), Bytes{});
  // The event waits until the host unlocks the keyboard.
  CHECK_EQ(t.host("04 11 00 08" + kReadModified), bytes("07 0A 74 11 01 02 \"A\""));
  t.host(screen);
  CHECK_EQ(t.mouse(3, 4, Action::Press, Button::Left, true), Bytes{});
  CHECK_EQ(t.mouse(5, 6, Action::Release, Button::Left, true), bytes("05 06 80 03 04 72 11 01 02 \"A\""));
  // The host can remove all of the functions.
  t.host(screen);
  t.host("04 11 00 00" + field("01 01", "55 00 00 00"));
  CHECK_EQ(t.mouse(7, 9, Action::Press, Button::Right), Bytes{});
  CHECK_EQ(t.host("04 11 00 00" + field("01 01", "55 00 00 00 40 04")), bytes("10 05 01 10"));
}
