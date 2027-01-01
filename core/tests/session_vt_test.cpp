// SPDX-License-Identifier: AGPL-3.0-only
// The expected bytes are from the VT220 Programmer Reference Manual (EK-VT220-RM)
// and from the xterm document "Control Sequences".
#include "openpcomm/session_vt.h"

#include <vector>

#include "host_script.h"
#include "openpcomm/utf8.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

/// A session with a host that echoes and uses the binary mode, thus the bytes
/// of the terminal go through Telnet without a change.
struct TesterSession {
  SessionVt session;

  explicit TesterSession(ScreenVt::Options terminal = {}, bool backspace_is_delete = true)
      : session({std::move(terminal), backspace_is_delete}) {
    session.connected({});
    session.receive(bytes("FF FB 01 FF FB 00 FF FD 00"), {});
    session.take_output();
  }
  /// Give text from the host and return the answer.
  Bytes host(const std::string& text) {
    session.receive(Bytes(text.begin(), text.end()), {});
    return session.take_output();
  }
  /// Press a key and return the bytes for the host.
  Bytes key(Key key) {
    session.key(key);
    return session.take_output();
  }
  /// Type characters and return the bytes for the host.
  Bytes type(std::u32string_view text) {
    for (const char32_t c : text) {
      session.type(c);
    }
    return session.take_output();
  }
  /// Return the text at the start of a row, from 1.
  std::string row(int number, std::size_t length) const {
    return test::screen_text(session.screen(), number, 1, length);
  }
  /// Return all cells.
  std::vector<DisplayCell> cells() const {
    std::vector<DisplayCell> out(static_cast<std::size_t>(session.screen().size()));
    session.screen().render(out);
    return out;
  }
};

/// Return lines with numbers.
std::string lines(int first, int last) {
  std::string out;
  for (int i = first; i <= last; ++i) {
    out += "\r\nline " + std::to_string(i);
  }
  return out;
}

}  // namespace

TEST(vt_session_shows_text) {
  TesterSession t({.machine = "xterm"});
  CHECK_EQ(t.host("Hello\r\n\x1b[1;4;31mred\x1b[0m \x1b[7mback\x1b[0m"), Bytes{});
  CHECK_EQ(t.row(1, 5), "Hello");
  CHECK_EQ(t.row(2, 8), "red back");
  const auto cells = t.cells();
  CHECK(cells[0].foreground == Color::InputNormal);
  CHECK(cells[0].background == Color::Neutral);
  CHECK(cells[80].underline);
  CHECK(cells[80].foreground != Color::InputNormal);
  // Reverse video changes the two default colors.
  CHECK(cells[84].foreground == Color::Neutral);
  CHECK(cells[84].background == Color::InputNormal);
  CHECK_EQ(t.session.info().row, 2);
  CHECK_EQ(t.session.info().column, 9);
}

TEST(vt_session_split_input) {
  const std::string text = "\x1b[2;3H\xe2\x82\xac \x1b(0q\x1b(B\x1bPtext\x1b\\\x1b#6wide\x1b]2;name\a";
  TesterSession whole({.machine = "xterm"}), parts({.machine = "xterm"});
  whole.host(text);
  for (const char c : text) {
    parts.host(std::string(1, c));
  }
  CHECK(whole.cells() == parts.cells());
  CHECK_EQ(whole.row(2, 9), "  € ─wide");
  CHECK(whole.cells()[80].line == LineSize::DoubleWidth);
  CHECK_EQ(parts.session.title(), "name");
}

TEST(vt_session_identification) {
  const struct {
    const char* machine;
    const char* answer;
  } kAnswers[] = {
      {"VT100", "\x1b[?1;2c"}, {"VT220", "\x1b[?62;1;2;6;7;8;9c"}, {"VT340", "\x1b[?63;1;2;3;4;6;7;8;9c"}};
  for (const auto& item : kAnswers) {
    TesterSession t({.machine = item.machine});
    CHECK_EQ(t.host("\x1b[c"), bytes("'" + std::string(item.answer) + "'"));
  }
  CHECK_EQ(TesterSession({.machine = "VT52"}).host("\x1bZ"), bytes("1B '/K'"));
  CHECK_EQ(TesterSession({.machine = "VT100"}).host("\x1b[?2l\x1bZ"), bytes("1B '/Z'"));
  TesterSession t;
  CHECK_EQ(t.host("\x1b[5n"), bytes("1B '[0n'"));
  CHECK_EQ(t.host("\x1b[3;7H\x1b[6n"), bytes("1B '[3;7R'"));
  // S8C1T: the answers start with one byte.
  CHECK_EQ(t.host("\x1b G\x1b[5n"), bytes("9B '0n'"));
  CHECK_EQ(t.key(Key::Up), bytes("9B 'A'"));
}

TEST(vt_session_telnet_names) {
  const auto names = [](const char* machine) {
    SessionVt session({.terminal = {.machine = machine}});
    session.connected({});
    session.receive(bytes("FF FD 18"), {});
    session.take_output();
    std::vector<Bytes> out;
    for (int i = 0; i < 3; ++i) {
      session.receive(bytes("FF FA 18 01 FF F0"), {});
      const Bytes answer = session.take_output();
      out.emplace_back(answer.begin() + 4, answer.end() - 2);
    }
    return out;
  };
  CHECK((names("VT340") == std::vector{bytes("'VT340'"), bytes("'DEC-VT340'"), bytes("'VT100'")}));
  CHECK((names("VT52") == std::vector{bytes("'VT52'"), bytes("'VT52'"), bytes("'VT52'")}));
  CHECK((names("xterm")[0] == bytes("'XTERM-256COLOR'")));
}

TEST(vt_session_keys) {
  TesterSession t;
  CHECK_EQ(t.key(Key::Enter), bytes("0D"));
  CHECK_EQ(t.key(Key::Up), bytes("1B '[A'"));
  CHECK_EQ(t.host("\x1b[?1h\x1b=\x1b[20h"), Bytes{});
  CHECK_EQ(t.key(Key::Up), bytes("1B 'OA'"));
  CHECK_EQ(t.key(Key::Keypad5), bytes("1B 'Ou'"));
  CHECK_EQ(t.key(Key::Enter), bytes("0D 0A"));
  CHECK_EQ(t.key(Key::Find), bytes("1B '[1~'"));
  CHECK_EQ(t.key(Key::Backspace), bytes("7F"));
  CHECK_EQ(TesterSession({}, false).key(Key::Backspace), bytes("08"));
  t.session.key(Key::Break);
  CHECK_EQ(t.session.take_output(), bytes("FF F3"));
  // ESC [ ? 2 l starts the VT52 mode, and ESC < ends it.
  t.host("\x1b[?2l");
  CHECK_EQ(t.key(Key::Up), bytes("1B 'A'"));
  t.host("\x1b<\x1b[?1l");
  CHECK_EQ(t.key(Key::Up), bytes("1B '[A'"));
  // The keys of xterm.
  TesterSession xterm({.machine = "xterm"});
  CHECK_EQ(xterm.key(Key::Find), bytes("1B '[H'"));
  CHECK_EQ(xterm.key(Key::F5), bytes("1B '[15~'"));
  CHECK_EQ(xterm.key(Key::Keypad5), bytes("'5'"));
}

TEST(vt_session_user_defined_keys) {
  TesterSession t;
  // DECUDK: key 17 is F6 and key 34 is F20. The text is in hexadecimal.
  t.host("\x1bP1;1|17/4869;34/0D\x1b\\");
  CHECK_EQ(t.key(Key::UserF6), bytes("'Hi'"));
  CHECK_EQ(t.key(Key::UserF20), bytes("0D"));
  CHECK_EQ(t.key(Key::F6), bytes("1B '[17~'"));
  CHECK_EQ(t.key(Key::UserF1), Bytes{});
  CHECK_EQ(TesterSession({.machine = "VT100"}).key(Key::UserF6), Bytes{});
}

TEST(vt_session_characters) {
  // The same character in each set. ISO 8859-15 has the euro sign.
  CHECK_EQ(TesterSession().type(U"é€"), bytes("C3 A9 E2 82 AC"));
  TesterSession latin9({.encoding = VtEncoding::Latin9});
  CHECK_EQ(latin9.type(U"é€"), bytes("E9 A4"));
  latin9.host("\xe9\xa4");
  CHECK_EQ(latin9.row(1, 2), "é€");
  TesterSession dec({.encoding = VtEncoding::DecMultinational});
  CHECK_EQ(dec.type(U"é€"), bytes("E9"));
  CHECK(dec.session.take_alarm());
  CHECK(!dec.session.take_alarm());
  // A PC terminal has code page 437 and a bitmap for each character.
  TesterSession pc({.machine = "ANSI"});
  CHECK_EQ(pc.session.screen().rows(), 24);
  CHECK_EQ(pc.type(U"é"), bytes("82"));
  pc.host("\xdb\x82");
  CHECK_EQ(pc.row(1, 2), "█é");
  CHECK(pc.cells()[0].bitmap);
  const ScreenSize size = pc.session.terminal().bitmap_size(U'█');
  CHECK((size == ScreenSize{16, 8}));
  CHECK_EQ(pc.session.terminal().bitmap_row(U'█', 0), 0xffu);
  TesterSession no_bitmaps({.machine = "ANSI", .bitmap_font = false});
  no_bitmaps.host("x");
  CHECK(!no_bitmaps.cells()[0].bitmap);
  CHECK((TesterSession().session.terminal().bitmap_size(U'A') == ScreenSize{0, 0}));
}

TEST(vt_session_coding_system) {
  // ESC % @ selects the 8-bit sets, and ESC % G selects UTF-8 (ISO 2022).
  TesterSession t({.machine = "VT340"});
  t.host("\x1b%@\x1b-A\x1b~\xe9");
  CHECK_EQ(t.type(U"é"), bytes("E9"));
  t.host("\x1b%G\xc3\xa9");
  CHECK_EQ(t.type(U"é"), bytes("C3 A9"));
  CHECK_EQ(t.row(1, 2), "éé");
  // The British set in G1, with G1 in the right half of the code table.
  TesterSession british({.machine = "VT340", .encoding = VtEncoding::DecMultinational});
  british.host("\x1b)A\x1b~\xa3#");
  CHECK_EQ(british.row(1, 2), "£#");
  // For an ISO set, the sequence has no function.
  TesterSession latin9({.encoding = VtEncoding::Latin9});
  latin9.host("\x1b%@\xa4");
  latin9.host("\xa4");
  CHECK_EQ(latin9.row(1, 2), "€€");
}

TEST(vt_session_bold_color) {
  // A bold color is bright on a PC terminal, and a bold font on a VT525.
  TesterSession pc({.machine = "ANSI"});
  pc.host("\x1b[31mA\x1b[1mB");
  CHECK(pc.cells()[0].foreground != pc.cells()[1].foreground);
  TesterSession dec({.machine = "VT525"});
  dec.host("\x1b[31mA\x1b[1mB");
  CHECK(dec.cells()[0].foreground == dec.cells()[1].foreground);
  CHECK(dec.cells()[1].bold);
}

TEST(vt_session_loaded_characters) {
  // DECDLD: load a bitmap for the code X'21' of the set "@", 8 pixels wide.
  TesterSession t({.bitmap_font = false});
  t.host("\x1bP1;1;1;8;0;2;10;0{ @~??????~/~??????~\x1b\\\x1b( @!");
  const DisplayCell cell = t.cells()[0];
  CHECK(cell.bitmap);
  const Screen& screen = t.session.screen();
  CHECK_EQ(screen.bitmap_size(cell.character).columns, 8);
  CHECK_EQ(screen.bitmap_row(cell.character, 0), 0x81u);
}

TEST(vt_session_compose) {
  TesterSession t;
  t.session.key(Key::Compose);
  CHECK(t.session.info().compose);
  CHECK_EQ(t.type(U"e'"), bytes("C3 A9"));
  CHECK(!t.session.info().compose);
  // A wrong sequence sends nothing and sounds the alarm.
  t.session.key(Key::Compose);
  CHECK_EQ(t.type(U"qq"), Bytes{});
  CHECK(t.session.take_alarm());
  // A key stops the sequence.
  t.session.key(Key::Compose);
  CHECK_EQ(t.key(Key::Up), bytes("1B '[A'"));
  CHECK_EQ(t.type(U"e"), bytes("'e'"));
}

TEST(vt_session_size_from_the_host) {
  TesterSession t;
  t.session.receive(bytes("FF FD 1F"), {});
  t.session.take_output();
  // DECCOLM: the text after the command uses the new size at once.
  CHECK_EQ(t.host("\x1b[?40h\x1b[?3h\x1b[1;132Hx\x1b[6n"), bytes("FF FA 1F 00 84 00 18 FF F0 1B '[1;132R'"));
  CHECK_EQ(t.session.screen().columns(), 132);
  CHECK_EQ(test::screen_text(t.session.screen(), 1, 132, 1), "x");
  CHECK_EQ(t.host("\x1b[?3l"), bytes("FF FA 1F 00 50 00 18 FF F0"));
  CHECK_EQ(t.session.screen().columns(), 80);
  // A new connection starts with the size of the profile.
  t.host("\x1b[?3h");
  t.session.disconnected();
  CHECK_EQ(t.session.screen().columns(), 132);
  t.session.connected({});
  CHECK_EQ(t.session.screen().columns(), 80);
}

TEST(vt_session_history) {
  TesterSession t({.size = {24, 80}, .history = 10});
  t.host(lines(1, 30));
  CHECK_EQ(t.session.history(), 7);
  t.session.scroll(3);
  CHECK_EQ(t.row(1, 6), "line 4");
  CHECK(!t.session.screen().cursor_visible());
  // New text does not move the rows that the user reads.
  t.host(lines(31, 32));
  CHECK_EQ(t.row(1, 6), "line 4");
  CHECK_EQ(t.session.info().scrolled, 5);
  // The history has a limit.
  t.host(lines(33, 60));
  CHECK_EQ(t.session.history(), 10);
  t.session.scroll(100);
  CHECK_EQ(t.row(1, 7), "line 27");
  t.session.scroll(-4);
  CHECK_EQ(t.row(1, 7), "line 31");
  // The user types: the newest rows come back.
  t.type(U"x");
  CHECK_EQ(t.session.info().scrolled, 0);
  CHECK(t.session.screen().cursor_visible());
  CHECK_EQ(t.row(24, 7), "line 60");
}

TEST(vt_session_hold_screen) {
  TesterSession t;
  CHECK_EQ(t.key(Key::HoldScreen), bytes("13"));
  CHECK(t.session.info().inhibit == Inhibit::Hold);
  CHECK_EQ(t.host("later\x1b[5n"), Bytes{});
  CHECK_EQ(t.row(1, 5), "     ");
  CHECK_EQ(t.key(Key::HoldScreen), bytes("11 1B '[0n'"));
  CHECK_EQ(t.row(1, 5), "later");
  CHECK(t.session.info().inhibit == Inhibit::None);
}

TEST(vt_session_local_echo) {
  SessionVt session({});
  session.connected({});
  // The host suppresses Go Ahead, thus it reads characters and not lines.
  session.receive(bytes("FF FB 03"), {});
  session.take_output();
  session.type(U'a');
  CHECK_EQ(session.take_output(), bytes("'a'"));
  CHECK_EQ(test::screen_text(session.screen(), 1, 1, 2), "a ");
  session.disconnected();
  session.type(U'b');
  CHECK(session.info().inhibit == Inhibit::NotConnected);
  CHECK_EQ(session.take_output(), Bytes{});
}

TEST(vt_session_line_mode) {
  // The 3215 console of Hercules asks for the echo of the terminal. It reads
  // lines that end with CR LF, and CR NUL removes the line.
  SessionVt session({});
  session.connected({});
  session.receive(bytes("FF FD 18 FF FD 01"), {});
  CHECK_EQ(session.take_output(), bytes("FF FB 18 FF FC 01"));
  const auto type = [&](std::u32string_view text) {
    for (const char32_t c : text) {
      session.type(c);
    }
  };
  type(U"logoff");
  for (int i = 0; i < 2; ++i) {
    session.key(Key::Backspace);
  }
  type(U"n \u00e9x");
  session.key(Key::Backspace);
  CHECK_EQ(session.take_output(), Bytes{});
  CHECK_EQ(test::screen_text(session.screen(), 1, 1, 8), "logon \u00e9 ");
  session.key(Key::Enter);
  CHECK_EQ(session.take_output(), bytes("'logon ' C3 A9 0D 0A"));
  CHECK_EQ(session.info().row, 2);
  CHECK_EQ(session.info().column, 1);
  // Backspace cannot go into the text of the host.
  session.receive(bytes("'> '"), {});
  session.key(Key::Backspace);
  CHECK_EQ(test::screen_text(session.screen(), 2, 1, 2), "> ");
  CHECK_EQ(session.info().column, 3);
  // An empty line also goes to the host.
  session.key(Key::Enter);
  CHECK_EQ(session.take_output(), bytes("0D 0A"));
  // A control character sends the line immediately.
  type(U"ab");
  session.type(U'\x03');
  CHECK_EQ(session.take_output(), bytes("'ab' 03"));
  // The host starts to echo. The line that it does not have goes first.
  type(U"c");
  session.receive(bytes("FF FB 01"), {});
  type(U"d");
  CHECK_EQ(session.take_output(), bytes("FF FD 01 'cd'"));
}

TEST(vt_session_answerback_and_bell) {
  TesterSession t({.answerback = "ID 7"});
  CHECK_EQ(t.host("\x05"), bytes("'ID 7'"));
  CHECK_EQ(t.key(Key::Answerback), bytes("'ID 7'"));
  CHECK(!t.session.take_alarm());
  t.host("\a");
  CHECK(t.session.take_alarm());
}

TEST(vt_session_mouse) {
  TesterSession t({.machine = "xterm"});
  MouseEvent event;
  event.position = 82;
  const auto send = [&] {
    t.session.mouse(event);
    return t.session.take_output();
  };
  CHECK_EQ(send(), Bytes{});
  t.host("\x1b[?1000h\x1b[?1006h");
  CHECK_EQ(send(), bytes("1B '[<0;3;2M'"));
  event.action = MouseEvent::Action::Release;
  CHECK_EQ(send(), bytes("1B '[<0;3;2m'"));
  event = {.button = MouseEvent::Button::WheelUp, .position = 82};
  CHECK_EQ(send(), bytes("1B '[<64;3;2M'"));
  // The host does not want the wheel: it shows old rows.
  t.host("\x1b[?1000l" + lines(1, 30));
  CHECK_EQ(send(), Bytes{});
  CHECK_EQ(t.session.info().scrolled, 3);
}

TEST(vt_session_printer) {
  TesterSession t;
  t.host("one\x1b[5itwo\r\n\x1b[4ithree");
  CHECK_EQ(t.session.take_printed(), "two\r\n");
  CHECK_EQ(t.row(1, 8), "onethree");
  CHECK_EQ(t.session.take_printed(), "");
  // The user does not want the text. It still does not go to the screen.
  SessionVt quiet({.terminal = {}, .host_printing = false});
  quiet.connected({});
  quiet.receive(bytes("1B '[5itwo' 1B '[4ix'"), {});
  CHECK_EQ(quiet.take_printed(), "");
  CHECK_EQ(test::screen_text(quiet.screen(), 1, 1, 2), "x ");
}

// The codes are from the VT330/VT340 Programmer Reference Manual, volume 1
// (EK-VT3XX-TP), chapter 9.
TEST(vt_session_local_editing) {
  TesterSession t({.machine = "VT340", .encoding = VtEncoding::Latin1, .local_editing = true});
  // A form: the name of the field is protected.
  t.host("\x1b[1\"qName:\x1b[0\"q John\x1b[1;7H\x1b[2;1H");
  CHECK_EQ(t.key(Key::EditMode), Bytes{});
  CHECK(t.session.info().editing);
  CHECK_EQ(t.key(Key::Up), Bytes{});
  CHECK_EQ(t.key(Key::Tab), Bytes{});
  CHECK_EQ(t.session.screen().cursor(), 5);
  CHECK_EQ(t.key(Key::Right), Bytes{});
  // The keys change the screen only, and the keypad types its characters.
  CHECK_EQ(t.key(Key::Insert), Bytes{});
  CHECK(t.session.info().insert);
  CHECK_EQ(t.type(U"J\u00e9 "), Bytes{});
  CHECK_EQ(t.key(Key::Keypad7), Bytes{});
  CHECK_EQ(t.key(Key::KeypadMinus), Bytes{});
  CHECK_EQ(t.row(1, 15), "Name: J\xc3\xa9 7-John");
  // Transmit sends the unprotected text of the line, here without spaces at
  // the end, and the characters that DECTTC sets: FF.
  CHECK_EQ(t.host("\x1b[?11h\x1b[1l\x1b[?13h\x1b[1|"), Bytes{});
  CHECK_EQ(t.key(Key::KeypadEnter), bytes("' J' E9 ' 7-John' 0D 0C"));
  // A function key has its usual code.
  CHECK_EQ(t.key(Key::F6), bytes("1B '[17~'"));
  t.key(Key::EditMode);
  CHECK(!t.session.info().editing);
  CHECK_EQ(t.type(U"a"), bytes("'a'"));
}

TEST(vt_session_local_editing_needs_permission) {
  TesterSession t({.machine = "VT340"});
  CHECK_EQ(t.host("secret\x1b[?10h\x1b" "5"), Bytes{});
  CHECK_EQ(t.key(Key::EditMode), Bytes{});
  CHECK(!t.session.info().editing);
  CHECK_EQ(t.type(U"a"), bytes("'a'"));
}

TEST(vt_cursor_report_in_margins) {
  TesterSession t({.machine = "VT420", .size = {2, 20}});
  t.host("\x1b[?69h\x1b[5;12s\x1b[?6h\x1b[2;4H");
  CHECK_EQ(t.host("\x1b[6n"), bytes("1B '[2;4R'"));
  CHECK_EQ(t.host("\x1b[?6n"), bytes("1B '[?2;4;1R'"));
}

TEST(vt_session_pastes_text) {
  TesterSession t({.machine = "xterm"});
  const auto paste = [&t](std::string_view text) {
    t.session.paste(text);
    const Bytes out = t.session.take_output();
    return std::string(out.begin(), out.end());
  };
  // A control sequence in the text must not operate at the host.
  CHECK_EQ(paste("ls\t\x1b[201~\x03\r\n\xc3\xa4\n"), "ls\t[201~\r\xc3\xa4");
  t.host("\x1b[?2004h");
  CHECK_EQ(paste("a\nb\n"), "\x1b[200~a\rb\x1b[201~");
  t.session.key(Key::HoldScreen);
  t.session.take_output();
  CHECK_EQ(paste("a"), "");
}

TEST(vt_screen_text) {
  TesterSession t({.machine = "VT420"});
  t.host("one  \r\n\x1b#6two\r\n\x1b[8mhidden");
  CHECK_EQ(t.session.screen().text(), "one\r\ntwo\r\n");
  t.host("\x1b[2J");
  CHECK_EQ(t.session.screen().text(), "");
}
