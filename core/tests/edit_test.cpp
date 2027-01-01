// SPDX-License-Identifier: AGPL-3.0-only
// Tests of blocks, of paste and undo in 3270 and 5250 fields, and of tables.
#include "host_script.h"
#include "openpcomm/session3270.h"
#include "openpcomm/session5250.h"
#include "openpcomm/table.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

constexpr Session::Clock::time_point kStart{};
constexpr const char* kNegotiation =
    "IAC DO TERMINAL-TYPE IAC SB TERMINAL-TYPE 01 IAC SE IAC DO END-OF-RECORD IAC WILL END-OF-RECORD IAC DO BINARY "
    "IAC WILL BINARY";

/// Return the options of a session with a code page.
Session3270::Options options_for(int code_page) {
  Session3270::Options out;
  out.terminal.codepage = CodePage::find(code_page);
  return out;
}

/// A 3270 session that shows a screen.
struct Session3270Test {
  Session3270 session;

  /// @param screen     The data of the Write command, without the end of record.
  /// @param code_page  The host code page.
  explicit Session3270Test(const std::string& screen, int code_page = 37)
      : session(options_for(code_page)) {
    session.connected(kStart);
    session.receive(bytes(kNegotiation), kStart);
    session.receive(bytes(screen + " IAC EOR"), kStart);
    session.take_output();
  }
  /// Return the characters of a part of the screen.
  std::string row(int number, int column, int length) const {
    return test::screen_text(session.screen(), number, column, static_cast<std::size_t>(length));
  }
};

/// Two input fields of 5 positions in row 1 and in row 2, each with a label
/// before it. The cursor is in the first one.
constexpr const char* kForm =
    "f5 c3 11 40 40 1d 60 \"AA\" 11 40 c5 1d 40 13 11 40 4b 1d 60 \"BB\" 11 40 50 1d 40 11 40 d6 1d 60 "
    "11 c1 50 1d 60 \"CC\" 11 c1 d5 1d 40 11 c1 5b 1d 60 \"DD\" 11 c1 60 1d 40 11 c1 e6 1d 60";

/// Return the text that a block of lines gives.
std::vector<std::u32string> lines(std::initializer_list<std::u32string> rows) { return rows; }

/// Return a table as text, with / between cells and \n after each row.
std::string shown(const Table& table) {
  std::string out;
  for (const auto& row : table) {
    for (const TableCell& cell : row) {
      if (const auto* number = std::get_if<double>(&cell)) {
        out += "#" + std::to_string(static_cast<int>(*number * 100));
      } else if (const auto* text = std::get_if<std::string>(&cell)) {
        out += *text;
      }
      out += '/';
    }
    out += '\n';
  }
  return out;
}

}  // namespace

TEST(blocks_of_the_screen) {
  CHECK(Block::between(5, 9, 2, 3) == (Block{2, 3, 4, 7}));
  CHECK((Block{2, 3, 4, 7}).contains(5, 9));
  CHECK(!(Block{2, 3, 4, 7}).contains(6, 9));
  Session3270Test t(kForm);
  CHECK_EQ(t.session.screen().text({0, 1, 2, 3}), "AA\r\nCC");
  CHECK_EQ(t.session.screen().text({0, 2, 1, 80}), "A         BB");
  CHECK_EQ(t.session.screen().text({22, 70, 9, 90}), "\r\n");
}

TEST(paste_keeps_the_columns) {
  Session3270Test t(kForm);
  const std::string text = "one\r\ntwo\r\n";
  CHECK_EQ(t.session.paste(text), text.size());
  CHECK_EQ(t.row(1, 7, 5), "one  ");
  CHECK_EQ(t.row(2, 7, 5), "two  ");
  // Characters for protected positions are lost.
  t.session.point(6);
  CHECK_EQ(t.session.paste("1234567890abcdefghij"), 20u);
  CHECK_EQ(t.row(1, 1, 24), " AA   12345 BB   bcdef  ");
  CHECK(t.session.info().inhibit == Inhibit::None);
  // With this rule, the text stops there.
  t.session.point(6);
  CHECK_EQ(t.session.paste("54321xyz", {.stop_at_protected = true}), 5u);
  CHECK_EQ(t.row(1, 7, 5), "54321");
}

TEST(paste_two_byte_characters) {
  // The label stays between its columns, and each wide character uses two.
  Session3270Test t("f5 c3 11 40 40 29 02 c0 40 fe 01 13 11 40 4a 1d 60 \"BB\" 11 40 4d 29 02 c0 40 fe 01 11 40 5a 1d 60", 939);
  const auto codes = [&t](int first, int count) {
    const Bytes all = dynamic_cast<const FieldScreen&>(t.session.screen()).codes();
    return test::words(ByteView(all).subspan(static_cast<std::size_t>(first), static_cast<std::size_t>(count)));
  };
  CHECK_EQ(t.session.paste("a\xe6\x97\xa5\xe3\x82\xa2" "bxx\xe3\x82\xa2"), 14u);
  CHECK_EQ(codes(1, 9), "81 0e 45 62 43 81 0f 82 a7");
  CHECK_EQ(codes(11, 2), "c2 c2");
  CHECK_EQ(codes(14, 4), "0e 43 81 0f");
  // The copy has one character for two columns.
  CHECK_EQ(t.session.screen().text({0, 1, 1, 9}), "a \xe6\x97\xa5\xe3\x82\xa2 bx");
  t.session.undo();
  CHECK_EQ(codes(1, 9), "00 00 00 00 00 00 00 00 00");
}

TEST(paste_gives_an_error_if_nothing_fits) {
  Session3270Test t(kForm);
  t.session.point(1);
  CHECK_EQ(t.session.paste("x"), 0u);
  CHECK(t.session.info().inhibit == Inhibit::ProtectedField);
}

TEST(paste_from_field_to_field) {
  constexpr PasteRules kFields{.flow = PasteRules::Flow::Fields};
  Session3270Test t(kForm);
  // A full field and the tab after it are one step. Long text continues.
  CHECK_EQ(t.session.paste("12345\tab\r\nlongword", kFields), 18u);
  CHECK_EQ(t.row(1, 7, 5), "12345");
  CHECK_EQ(t.row(1, 18, 5), "ab   ");
  CHECK_EQ(t.row(2, 7, 5), "longw");
  CHECK_EQ(t.row(2, 18, 5), "ord  ");
  // The remainder that has no field is for the next paste.
  t.session.point(80 + 17);
  const std::string rest = "x\ty\tz";
  CHECK_EQ(t.session.paste(rest, kFields), 2u);
}

TEST(paste_in_a_block) {
  Session3270Test t("f5 c3 13");  // A screen without fields.
  CHECK_EQ(t.session.paste("abcdef\ngh\nij", {}, Block{2, 10, 2, 4}), 10u);
  CHECK_EQ(t.row(3, 10, 8), " abcd   ");
  CHECK_EQ(t.row(4, 10, 8), " gh     ");
  CHECK_EQ(t.session.paste("abcdef\ngh", {.wrap = true}, Block{5, 10, 3, 4}), 9u);
  CHECK_EQ(t.row(6, 10, 8), " abcd   ");
  CHECK_EQ(t.row(7, 10, 8), " ef     ");
  CHECK_EQ(t.row(8, 10, 8), " gh     ");
}

TEST(erase_and_undo) {
  Session3270Test t(kForm);
  t.session.paste("abcde");
  CHECK(!t.session.erase({0, 0, 1, 4}));
  CHECK(t.session.erase({0, 7, 1, 2}));
  CHECK_EQ(t.row(1, 7, 5), "a  de");
  CHECK(t.session.can_undo());
  t.session.undo();
  CHECK_EQ(t.row(1, 7, 5), "abcde");
  CHECK(!t.session.can_undo());
  // The host receives spaces for the characters before the end.
  t.session.erase({0, 7, 1, 2});
  t.session.key(Key::Enter);
  CHECK_EQ(t.session.take_output(), bytes("7d 40 4c 11 40 c6 \"a  de\" IAC EOR"));
  t.session.receive(bytes("f1 c3 IAC EOR"), kStart);
  CHECK(!t.session.can_undo());
}

TEST(edit_in_5250_fields) {
  Session5250 session{{}};
  session.connected(kStart);
  session.receive(bytes(kNegotiation), kStart);
  // Clear the screen and write two fields of 5 characters. The first one
  // has only capital letters and needs a field exit key.
  const Bytes data = bytes("04 40 04 11 00 08 11 02 05 1d 40 60 20 00 05 11 03 05 1d 40 00 20 00 05 13 02 06 04 52 00 00");
  constexpr int kHeader = 10;
  Bytes record;
  append16(record, kHeader + static_cast<int>(data.size()));
  append(record, bytes("12 a0 00 00 04 00 00 03"));
  append(record, data);
  append(record, bytes("IAC EOR"));
  session.receive(record, kStart);
  session.take_output();
  const auto row = [&session](int number) { return test::screen_text(session.screen(), number, 6, 7); };
  CHECK_EQ(session.paste("abcdefgh\nxy"), 11u);
  CHECK_EQ(row(2), "ABCDE  ");
  CHECK_EQ(row(3), "xy     ");
  CHECK(session.erase({1, 0, 2, 7}));
  CHECK_EQ(row(2), "  CDE  ");
  session.undo();
  CHECK_EQ(row(2), "ABCDE  ");
  CHECK_EQ(row(3), "xy     ");
  CHECK_EQ(session.paste("q", {}, Block{2, 7, 1, 1}), 1u);
  CHECK_EQ(row(3), "xyq    ");
}

TEST(numbers_in_text) {
  CHECK(to_number("12") == 12.0);
  CHECK(to_number("+69") == 69.0);
  CHECK(to_number("$1,234.50") == 1234.5);
  CHECK(to_number("-$5") == -5.0);
  CHECK(to_number("12.50-") == -12.5);
  CHECK(to_number("0.5") == 0.5);
  CHECK(to_number("0") == 0.0);
  for (const char* text : {"", "-", ".", "00123", "1,23", "1.2.3", "12a", "1234567890123456", "2027-01-01", "5-5"}) {
    CHECK(!to_number(text));
  }
}

TEST(tables_from_the_screen) {
  const auto ruled = lines({U"+------+----+----+", U"| Year |  A | B  |", U"+======+====+====+", U"| 1990 | 60 |-63 |",
                            U"| 1991 |+69 | 69 |", U"+------+----+----+"});
  CHECK_EQ(shown(make_table(ruled)), "Year/A/B/\n#199000/#6000/#-6300/\n#199100/#6900/#6900/\n");
  // Two words stay together, and a number is a column of its own.
  const auto list = lines({U"Jane Smith 12  $1,200.00", U"Alex Jones  7     $35.10", U"Mo   Brown  9"});
  CHECK_EQ(shown(make_table(list)), "Jane Smith/#1200/#120000/\nAlex Jones/#700/#3510/\nMo   Brown/#900//\n");
  CHECK_EQ(shown(make_table(list, {.numbers = false})),
           "Jane Smith/12/$1,200.00/\nAlex Jones/7/$35.10/\nMo   Brown/9//\n");
  CHECK_EQ(shown(make_table(lines({U"--", U" a  b"}), {.split = false, .skip_rules = false})), "--/\na  b/\n");
}

TEST(spreadsheet_formats) {
  const Table table = {{std::string("a;\"b"), 2.5}, {TableCell(), std::string("\xc3\xa4")}};
  CHECK_EQ(to_sylk(table), "ID;POpenPCOMM\r\nC;Y1;X1;K\"a;;\"\"b\"\r\nC;Y1;X2;K2.5\r\nC;Y2;X2;K\"\xe4\"\r\nE\r\n");
  CHECK_EQ(to_biff3(table),
           bytes("09 02 06 00 03 00 10 00 00 00 42 00 02 00 01 80 00 02 0a 00 00 00 02 00 00 00 02 00 00 00 "
                 "04 02 0c 00 00 00 00 00 00 00 04 00 61 3b 22 62 03 02 0e 00 00 00 01 00 00 00 "
                 "00 00 00 00 00 00 04 40 04 02 09 00 01 00 01 00 00 00 01 00 e4 0a 00 00 00"));
  // The formats have no code for this character.
  CHECK_EQ(to_sylk({{std::string("\xe2\x82\xac")}}), "");
  CHECK_EQ(to_biff3({{std::string("\xe2\x82\xac")}}), Bytes{});
}
