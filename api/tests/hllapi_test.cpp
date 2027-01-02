// SPDX-License-Identifier: AGPL-3.0-only
// Tests of EHLLAPI. The places of the bytes and the codes are from the public
// manual of the emulator programming interfaces.
#include "openpcomm/hllapi.h"

#include "api_host.h"
#include "openpcomm/mnemonics.h"

using namespace openpcomm;
using namespace test;
using Layout = Hllapi::Layout;

namespace {

/// A program that calls EHLLAPI.
struct Program {
  /// The values after a call.
  struct Result {
    std::string data;
    int length;
    int code;
  };

  Program(TestEmulator& emulator, Layout layout = Layout::Enhanced, std::uint64_t client = 1ull << 32)
      : hllapi(emulator, client, layout) {}

  /// Call a function.
  /// @param data      The data string.
  /// @param length    The length, or -1 for the length of the data.
  /// @param position  The position on the screen.
  Result operator()(int function, std::string data = "", int length = -1, int position = 0) {
    length = length < 0 ? static_cast<int>(data.size()) : length;
    data.resize(data.size() + 1);  // The functions do not change more than the data.
    hllapi.call(function, data.data(), length, position);
    data.pop_back();
    return {data, length, position};
  }
  /// Call a function and return only the code.
  int code(int function, const std::string& data = "", int length = -1, int position = 0) {
    return (*this)(function, data, length, position).code;
  }

  Hllapi hllapi;
};

/// Return text and bytes as one string.
std::string raw(const std::string& notation) {
  const Bytes data = bytes(notation);
  return {data.begin(), data.end()};
}

/// An emulator with one 3270 session.
struct OneSession : TestEmulator {
  OneSession() : session(add(TestSession::make_3270('A'))) {}
  TestSession& session;
};

/// Return the codes of a text with key names.
std::string keys(const std::string& text, bool vt = false) {
  const auto codes = parse_mnemonics(text, '@', *PcCodePage::find(1252), vt);
  if (!codes) {
    return "error";
  }
  std::ostringstream out;
  for (const std::uint32_t code : *codes) {
    out << std::hex << (code & 0xffffff) << (code & kApiKey ? "k " : code & kApiCommand ? "c " : " ");
  }
  return out.str();
}

/// Return the text with a key name for one key.
std::string name(Key key) { return mnemonic_of(api_key(key), '@', *PcCodePage::find(1252)); }

}  // namespace

TEST(mnemonics) {
  CHECK_EQ(keys("ab@@"), "61 62 40 ");
  CHECK_EQ(keys("@E"), "0k ");
  CHECK_EQ(keys("@C@x@y@z"), "1k 2k 3k 4k ");
  CHECK_EQ(keys("@1@9@a@o"), "5k dk ek 1ck ");
  CHECK_EQ(keys("@A@Q@A@H"), "1dk 1ek ");
  CHECK_EQ(keys("@"), "error");
  CHECK_EQ(keys("@A"), "error");
  CHECK_EQ(keys("@A@"), "error");
  CHECK_EQ(keys("@A@?"), "error");
  CHECK_EQ(keys("@M@A@M@Z@M@u@M@ ", true), "1 1a 1b 0 ");
  CHECK_EQ(name(Key::Attention), "@A@Q");
  CHECK_EQ(name(Key::EraseInput), "@A@F");
  CHECK_EQ(name(Key::Pf2), "@2");
  CHECK_EQ(name(Key::F7), "@7");
  CHECK_EQ(name(Key::Compose), "");
  // Each name gives its key again.
  for (int key = 0; key <= static_cast<int>(Key::EditMode); ++key) {
    const std::string text = name(static_cast<Key>(key));
    if (!text.empty()) {
      const auto codes = parse_mnemonics(text, '@', *PcCodePage::find(1252), key >= static_cast<int>(Key::F1));
      CHECK(codes && *codes == std::vector<std::uint32_t>{api_key(static_cast<Key>(key))});
    }
  }
}

TEST(hllapi_sample_program) {
  // The sample program of the manual: reset, connect, type, disconnect.
  OneSession emulator;
  Program program(emulator);
  CHECK_EQ(program.code(21), 0);
  CHECK_EQ(program.code(1, raw("'A' 00 00 00")), 0);
  CHECK_EQ(program.code(3, "@0Hello World!@E"), 0);
  emulator.sleep({});
  // The cursor is after the text: Enter, position 20, field at position 8.
  CHECK_EQ(emulator.session.sent, bytes("7d 40 d3 11 40 c7 \"Hello World!\" IAC EOR"));
  CHECK_EQ(program.code(2, raw("'A' 00 00 00")), 0);
  CHECK_EQ(program.code(2, raw("'A' 00 00 00")), 1);
}

TEST(hllapi_without_emulator) {
  TestEmulator emulator;
  Program program(emulator);
  CHECK_EQ(program.code(1, "A   "), 1);
  CHECK_EQ(program.code(5), 1);
  CHECK_EQ(program.code(77), 2);
  emulator.active = false;
  CHECK_EQ(program.code(21), 1);
  CHECK_EQ(program.code(1, "A   "), 1);
}

TEST(hllapi_copy_screen) {
  OneSession emulator;
  Program program(emulator);
  program(1, "A   ");
  const auto screen = program(5, std::string(1920, 'x'));
  CHECK_EQ(screen.code, 0);
  CHECK_EQ(screen.length, 1920);
  CHECK_EQ(screen.data.substr(0, 10), " USER     ");
  const auto part = program(8, "xxxxx", 4, 2);
  CHECK_EQ(part.data, "USERx");
  CHECK_EQ(part.code, 0);
  CHECK_EQ(program.code(8, "xxxxx", 4, 0), 7);
  CHECK_EQ(program.code(8, "xxxxx", 4, 1918), 2);
  CHECK_EQ(program.code(8, "xxxxx", 4, 1917), 0);

  // The options for attributes and for colors.
  CHECK_EQ(program(9, "ATTRB, NULLATTRB,ATTRB").length, 3);
  CHECK_EQ(program(8, "xxxxx", 5, 1).data, raw("e0 'USER'"));
  program(9, "NULLATTRB");
  CHECK_EQ(program(8, "xxxxx", 5, 1).data, raw("00 'USER'"));
  program(9, "NOATTRB NOBLANK");
  CHECK_EQ(program(8, "xxx", 3, 10).data, raw("00 00 00"));
  program(9, "EAB");
  // A protected field with the usual color has the attribute 0.
  CHECK_EQ(program(8, std::string(6, 'x'), 6, 2).data, raw("'U' 00 'S' 00 'E' 00"));
  emulator.session.show("f5 c3 11 40 40 29 03 c0 60 42 f2 41 f4 \"RED\"");
  CHECK_EQ(program(8, std::string(4, 'x'), 4, 2).data, raw("'R' d0 'E' d0"));
  program(9, "XLATE");
  CHECK_EQ(program(8, std::string(4, 'x'), 4, 2).data, raw("'R' 0c 'E' 0c"));
  const auto wrong = program(9, "EAB,WRONG,NOEAB");
  CHECK_EQ(wrong.code, 2);
  CHECK_EQ(wrong.length, 2);
}

TEST(hllapi_hidden_text) {
  OneSession emulator;
  Program program(emulator);
  program(1, "A   ");
  // A program can read protected data, but not a password.
  emulator.session.show("f5 c3 11 40 40 1d 6c \"KEY\" 1d 4c 13 \"ABC\" 1d 60");
  CHECK_EQ(program(8, std::string(8, 'x'), 8, 1).data, " KEY    ");
  program(9, "NODISPLAY");
  CHECK_EQ(program(8, std::string(8, 'x'), 8, 1).data, raw("20 00 00 00 20 00 00 00"));
}

TEST(hllapi_search) {
  OneSession emulator;
  Program program(emulator);
  program(1, "A   ");
  CHECK_EQ(program(6, "PASS").length, 82);
  CHECK_EQ(program(6, "PASS").code, 0);
  CHECK_EQ(program(6, "pass").code, 24);
  CHECK_EQ(program(6, "pass").length, 0);
  CHECK_EQ(program.code(6, "", 0), 2);
  CHECK_EQ(program(6, "S").length, 3);
  program(9, "SRCHFROM");
  CHECK_EQ(program(6, "S", 1, 4).length, 84);
  CHECK_EQ(program.code(6, "S", 1, 2000), 7);
  program(9, "SRCHBKWD");
  CHECK_EQ(program(6, "S", 1, 4).length, 85);
  CHECK_EQ(program.code(6, "S", 1, 86), 24);
  program(9, "SRCHALL STREOT EOT=;");
  CHECK_EQ(program(6, "USER;").length, 2);
  CHECK_EQ(program(30, "ER;", 0, 1).length, 4);
  CHECK_EQ(program.code(30, "ER;", 0, 82), 24);
}

TEST(hllapi_fields) {
  OneSession emulator;
  Program program(emulator);
  program(1, "A   ");
  // The field for the user starts at 8 and has 22 positions.
  CHECK_EQ(program(31, "  ", 2, 10).length, 8);
  CHECK_EQ(program(32, "  ", 2, 10).length, 22);
  CHECK_EQ(program(31, "N ", 2, 10).length, 31);
  CHECK_EQ(program(31, "NU", 2, 10).length, 88);
  CHECK_EQ(program(31, "PU", 2, 10).length, 88);
  CHECK_EQ(program(31, "PP", 2, 10).length, 2);
  CHECK_EQ(program(31, "P ", 2, 2).length, 97);
  CHECK_EQ(program.code(31, "X ", 2, 2), 2);
  CHECK_EQ(program.code(31, "N ", 2, 0), 7);
  // The attributes: protected, and an input field that does not show.
  CHECK_EQ(program(14, "", 0, 2).length, 0xe0);
  CHECK_EQ(program(14, "", 0, 90).length, 0xcc);

  CHECK_EQ(program.code(33, "SYDNEY", -1, 12), 0);
  auto field = program(34, std::string(22, 'x'), -1, 20);
  CHECK_EQ(field.data, "SYDNEY" + std::string(16, ' '));
  CHECK_EQ(field.code, 0);
  field = program(34, "xxxxx", 4, 20);
  CHECK_EQ(field.data, "SYDNx");
  CHECK_EQ(field.code, 6);
  CHECK_EQ(program.code(33, "SYDNEY", -1, 2), 5);
  CHECK_EQ(program.code(33, std::string(23, 'A'), -1, 12), 6);
  CHECK_EQ(program.code(15, "B", -1, 9), 0);
  CHECK_EQ(program(8, "xxx", 3, 8).data, "ABA");
  CHECK_EQ(program.code(15, "B", -1, 2), 5);
  // The host gets what the program wrote. The cursor did not move.
  CHECK_EQ(program(7).length, 8);

  // A screen without fields.
  emulator.session.show("f5 c3 \"READY\"");
  CHECK_EQ(program.code(31, "  ", 2, 1), 24);
  CHECK_EQ(program.code(14, "", 0, 1), 24);
  CHECK_EQ(program.code(34, "xx", 2, 1), 24);
  CHECK_EQ(program.code(15, "HI", -1, 81), 0);
  CHECK_EQ(program(8, "xxx", 3, 81).data, "HI ");
}

TEST(hllapi_keys) {
  OneSession emulator;
  Program program(emulator);
  program(1, "A   ");
  emulator.session.screens = {"f5 c3 11 40 40 1d 60 \"READY\" 1d 40 13"};
  // The second part waits for the answer of the host.
  CHECK_EQ(program.code(3, "ME@EOK"), 0);
  CHECK_EQ(program(8, std::string(9, 'x'), 9, 2).data, "READY OK ");
  // A key in a protected field locks the keyboard. The next call unlocks it.
  CHECK_EQ(program.code(40, "", 0, 2), 0);
  CHECK_EQ(program.code(3, "X"), 5);
  CHECK_EQ(program.code(4), 5);
  CHECK_EQ(program.code(3, "@TY"), 0);
  CHECK_EQ(program.code(4), 0);
  // Without an answer, the keyboard stays locked.
  program(9, "NORETRY NWAIT");
  CHECK_EQ(program.code(3, "@E"), 0);
  CHECK_EQ(program.code(4), 4);
  CHECK_EQ(program.code(3, "A"), 4);
  CHECK_EQ(program.code(1, "A   "), 4);
  CHECK_EQ(program.code(3, "@Q"), 2);
  program(9, "TWAIT");
  const auto start = emulator.time;
  CHECK_EQ(program.code(4), 4);
  CHECK(emulator.time - start >= std::chrono::minutes(1));
  CHECK_EQ(program.code(40, "", 0, 0), 7);
  CHECK_EQ(program.code(40, "", 0, 1921), 7);
}

TEST(hllapi_query_sessions) {
  OneSession emulator;
  emulator.add(TestSession::make_3270('B'));
  Program program(emulator), standard(emulator, Layout::Standard, 2ull << 32);
  auto list = program(10, std::string(32, 'x'));
  CHECK_EQ(list.code, 0);
  CHECK_EQ(list.length, 2);
  CHECK_EQ(list.data, raw("'A' 00 00 00 'host    H' 00 80 07 'B' 00 00 00 'host    H' 00 80 07"));
  list = standard(10, std::string(24, 'x'));
  CHECK_EQ(list.data, raw("'Ahost    H' 80 07 'Bhost    H' 80 07"));
  list = program(10, std::string(16, 'x'));
  CHECK_EQ(list.code, 2);
  CHECK_EQ(list.length, 2);

  auto status = program(22, "B" + std::string(19, '\0'));
  CHECK_EQ(status.code, 0);
  CHECK_EQ(status.data, raw("'B' 00 00 00 'host    D' 80 18 00 50 00 25 00"));
  status = standard(22, "B" + std::string(17, '\0'));
  CHECK_EQ(status.data, raw("'Bhost    D' 80 18 00 50 00 25 00 00"));
  CHECK_EQ(program.code(22, std::string(20, '\0')), 1);
  CHECK_EQ(program.code(22, "B"), 2);
  CHECK_EQ(program.code(22, "C" + std::string(19, '\0')), 1);

  // Row 2, column 3 is position 83.
  auto place = program(99, raw("'A' 00 00 00 'P' 00 00 00"), 0, 83);
  CHECK_EQ(place.length, 2);
  CHECK_EQ(place.code, 3);
  place = program(99, raw("'A' 00 00 00 'R' 00 00 00"), 2, 3);
  CHECK_EQ(place.code, 83);
  CHECK_EQ(program.code(99, raw("'A' 00 00 00 'R' 00 00 00"), 25, 3), 0);
  CHECK_EQ(program.code(99, raw("'A' 00 00 00 'X' 00 00 00"), 2, 3), 9999);
  CHECK_EQ(program.code(99, raw("'X' 00 00 00 'R' 00 00 00"), 2, 3), 9998);
}

TEST(hllapi_information_area) {
  OneSession emulator;
  Program program(emulator), standard(emulator, Layout::Standard, 1ull << 32);
  CHECK_EQ(program.code(13, std::string(104, 'x')), 1);
  program(1, "A   ");
  standard(1, "A");
  const auto area = program(13, std::string(104, 'x'));
  CHECK_EQ(area.code, 0);
  CHECK_EQ(area.data[0], '\x01');
  CHECK_EQ(area.data.substr(7, 2), raw("a0 20"));  // The letter A and X'20'.
  CHECK_EQ(static_cast<int>(area.data[81] & 0x1c), 0x14);  // An LU owns the screen. The system is ready.
  CHECK_EQ(area.data[82], '\x10');
  CHECK_EQ(standard(13, std::string(103, 'x')).data, area.data.substr(0, 103));
  CHECK_EQ(program.code(13, std::string(103, 'x')), 2);
  // Insert mode, then a wrong place.
  program(3, "@I");
  CHECK_EQ(program(13, std::string(104, 'x')).data[87], '\x80');
  program(40, "", 0, 2);
  program(3, "X");
  const auto locked = program(13, std::string(104, 'x'));
  CHECK_EQ(locked.code, 5);
  CHECK_EQ(locked.data[90], '\x08');
}

TEST(hllapi_sharing) {
  OneSession emulator;
  Program first(emulator, Layout::Enhanced, 1ull << 32), second(emulator, Layout::Enhanced, 2ull << 32);
  CHECK_EQ(first.code(1, "A   "), 0);
  CHECK_EQ(second.code(1, "A   "), 11);
  second(9, "SUPER_WRITE");
  CHECK_EQ(second.code(1, "A   "), 0);
  second(2);
  first(9, "WRITE_WRITE KEY$partners");
  CHECK_EQ(first.code(1, "A   "), 0);
  second(9, "WRITE_WRITE");
  CHECK_EQ(second.code(1, "A   "), 11);
  CHECK_EQ(second.code(9, "KEY$partner"), 2);
  second(9, "WRITE_WRITE KEY$partners");
  CHECK_EQ(second.code(1, "A   "), 0);
  // A process that ends gives the session free.
  first(21);
  second(21);
  CHECK_EQ(second.code(1, "A   "), 0);
  CHECK_EQ(first.code(1, "A   "), 11);
  emulator.service.clean([](std::uint32_t process) { return process != 2; });
  CHECK_EQ(first.code(1, "A   "), 0);

  // The lock stops the functions of the other programs.
  CHECK_EQ(first.code(60, raw("'A' 00 00 00 'LR' 00 00")), 0);
  CHECK_EQ(second.code(60, raw("'A' 00 00 00 'LR' 00 00")), 43);
  CHECK_EQ(second.code(60, raw("'A' 00 00 00 'UR' 00 00")), 43);
  emulator.on_sleep = [&] { first(60, raw("'A' 00 00 00 'UR' 00 00")); };
  CHECK_EQ(second.code(60, raw("'A' 00 00 00 'LQ' 00 00")), 0);
}

TEST(hllapi_updates) {
  OneSession emulator;
  Program program(emulator), standard(emulator, Layout::Standard, 2ull << 32);
  CHECK_EQ(program.code(24, "A   "), 8);
  CHECK_EQ(program.code(23, std::string(16, '\0')), 2);
  CHECK_EQ(program.code(23, raw("'A' 00 00 00 'B' 00 00 00 00 00 00 00 00 00 00 00")), 0);
  CHECK_EQ(program.code(24, "A   "), 0);
  emulator.session.show("f1 c3 11 5d 7f \"X\"");
  emulator.sleep({});
  CHECK_EQ(program.code(24, "A   "), 22);
  CHECK_EQ(program.code(24, "A   "), 0);
  // The wait ends with the event.
  program(9, "IPAUSE");
  emulator.on_sleep = [&] { emulator.session.show("f1 c3 11 5d 7f \"Y\""); };
  CHECK_EQ(program.code(18, "", 240), 26);
  CHECK_EQ(program.code(18, "", 0), 26);
  CHECK_EQ(program.code(24, "A   "), 22);
  emulator.on_sleep = nullptr;
  CHECK_EQ(program.code(18, "", 2), 0);
  CHECK_EQ(program.code(25, "A   "), 0);
  CHECK_EQ(program.code(25, "A   "), 8);

  // A message: the window X'1234', the task 1, the codes 22 and 23.
  const auto started = program(23, raw("'A' 00 00 00 'M' 00 00 00 34 12 00 00 'P' 00 00 00"));
  CHECK_EQ(started.code, 0);
  CHECK_EQ(started.data.substr(8, 2), raw("01 00"));
  CHECK_EQ(standard(23, raw("'AM' 78 56 00 00 'B'")).data, raw("'AM' 01 00 00 00 'B'"));
  emulator.log.clear();
  emulator.session.show("f1 c3 11 5d 7f \"Z\"");
  emulator.sleep({});
  CHECK_EQ(emulator.log.size(), std::size_t{2});
  CHECK_EQ(emulator.log.front(), "message 4660 49443 1 22 23");
  CHECK_EQ(emulator.log.back(), "message 22136 49443 1 22 23");

  // An event object.
  const auto event = program(23, raw("'A' 00 00 00 'A' 00 00 00 00 00 00 00 'B' 00 00 00"));
  CHECK_EQ(event.data.substr(8, 4), raw("00 01 00 00"));
  CHECK_EQ(emulator.events.at(0x100), false);
  emulator.session.show("f1 c3 11 5d 7f \"A\"");
  emulator.sleep({});
  CHECK_EQ(emulator.events.at(0x100), true);
  CHECK_EQ(program.code(24, "A   "), 22);
  CHECK_EQ(emulator.events.at(0x100), false);
  emulator.remove('A');
  CHECK_EQ(program.code(24, "A   "), 12);
  CHECK_EQ(program.code(21), 0);
  CHECK(emulator.events.empty());
}

TEST(hllapi_keystroke_intercept) {
  OneSession emulator;
  Program program(emulator);
  const auto press = [&](std::uint32_t code) { return emulator.service.take_key(emulator.session, code); };
  CHECK(!press('a'));
  program(1, "A   ");
  CHECK_EQ(program.code(11), 0);
  CHECK(press('a'));
  CHECK_EQ(emulator.session.beeps, 1);
  CHECK_EQ(program.code(12), 0);
  CHECK(!press('a'));

  const std::string get = raw("'A' 00 00 00") + std::string(8, ' ');
  CHECK_EQ(program.code(51, get), 8);
  CHECK_EQ(program.code(50, raw("'A' 00 00 00 'L' 00 00 00"), 1), 0);
  program(9, "NWAIT");
  CHECK_EQ(program.code(51, get), 25);
  CHECK(press('t') && press(api_key(Key::Pf2)) && press(api_key(Key::Attention)) && press(api_key(Key::Compose)));
  CHECK_EQ(program(51, get).data, raw("'A' 00 00 00 'At' 00 00 00 00 00 20"));
  CHECK_EQ(program(51, get).data, raw("'A' 00 00 00 'M@2' 00 00 00 00 20"));
  CHECK_EQ(program(51, get).data, raw("'A' 00 00 00 'M@A@Q' 00 00 20"));
  CHECK_EQ(program.code(51, get), 20);
  CHECK_EQ(program.code(52, raw("'A' 00 00 00 'A' 00 00 00")), 0);
  CHECK_EQ(program.code(52, raw("'A' 00 00 00 'R' 00 00 00")), 0);
  CHECK_EQ(emulator.session.beeps, 2);
  // The smallest buffer has 32 bytes, thus it keeps 10 keys.
  for (int i = 0; i < 11; ++i) {
    press('x');
  }
  CHECK_EQ(program.code(51, get), 31);
  CHECK_EQ(program.code(51, get), 0);
  CHECK_EQ(program.code(53, raw("'A' 00 00 00")), 0);
  CHECK(!press('a'));
  // Only the keys that the host gets.
  CHECK_EQ(program.code(50, raw("'A' 00 00 00 'D' 00 00 00"), 100), 0);
  CHECK(!press('a'));
  CHECK(press(api_key(Key::Enter)));
}

TEST(hllapi_close_and_communication) {
  OneSession emulator;
  Program program(emulator);
  CHECK(!emulator.service.closing(emulator.session));
  const auto started = program(41, raw("'A' 00 00 00 00 00 00 00 00 00 00 00"));
  CHECK_EQ(started.code, 0);
  CHECK_EQ(program.code(42, "A   "), 0);
  CHECK(emulator.service.closing(emulator.session));
  CHECK_EQ(program.code(42, "A   "), 26);
  CHECK_EQ(program.code(42, "A   "), 0);
  CHECK_EQ(program.code(43, "A   "), 0);
  CHECK(!emulator.service.closing(emulator.session));

  CHECK_EQ(program.code(80, raw("'A' 00 00 00 'C'") + std::string(11, '\0')), 0);
  emulator.session.connect(false);
  emulator.sleep({});
  CHECK_EQ(program.code(81, "A   "), 22);
  emulator.session.connect(true);
  emulator.sleep({});
  CHECK_EQ(program.code(81, "A   "), 21);
  CHECK_EQ(program.code(81, "A   "), 0);
  CHECK_EQ(program.code(82, "A   "), 0);
}

TEST(hllapi_transfer_and_macro) {
  OneSession emulator;
  Program program(emulator);
  using State = ApiProgress::State;
  emulator.session.transfer_state.state = State::Complete;
  CHECK_EQ(program.code(90, "c:\\a.txt a:test data (ascii crlf"), 3);
  CHECK_EQ(emulator.session.transfer_command, "send c:\\a.txt test data (ascii crlf 0");
  program(1, "A   ");
  program(9, "TIMEOUT=2");
  CHECK_EQ(program.code(91, "c:\\a.txt test data"), 3);
  CHECK_EQ(emulator.session.transfer_command, "receive c:\\a.txt test data 60");
  emulator.session.transfer_state = {State::Running, 0, ""};
  emulator.on_sleep = [&] { emulator.session.transfer_state = {State::Complete, 10, "TRANS04 x"}; };
  CHECK_EQ(program.code(90, "a b"), 4);
  emulator.session.transfer_state = {State::Running, 0, ""};
  emulator.on_sleep = [&] { program(92, "A   "); };
  CHECK_EQ(program.code(90, "a b"), 27);
  CHECK_EQ(program.code(90, std::string(256, 'a')), 2);

  CHECK_EQ(program.code(110, raw("00 00 'logon' 00"), 8), 0);
  CHECK_EQ(emulator.session.macro, "logon");
  CHECK_EQ(program.code(110, raw("00 00 'none' 00"), 7), 9);
}

TEST(hllapi_window) {
  OneSession emulator;
  Program program(emulator), standard(emulator, Layout::Standard, 2ull << 32);
  ApiWindow& window = emulator.session.window_state;
  window = {.flags = ApiWindow::kVisible | ApiWindow::kRestored, .x = 10, .y = 20, .width = 640, .height = 480,
            .window = 0x1a2b, .font_width = 8, .font_height = 16};
  const std::string query = raw("'A' 00 00 00 02 00") + std::string(22, '\0');
  CHECK_EQ(program.code(104, query), 1);
  CHECK_EQ(program.code(101, "A   "), 0);
  CHECK_EQ(program(104, query).data, raw("'A' 00 00 00 02 00 08 10 0a 00 00 00 14 00 00 00 80 02 00 00 e0 01 00 00 2b 1a 00 00"));
  CHECK_EQ(program(103, raw("'A' 00 00 00") + std::string(16, '\0')).data,
              raw("'A' 00 00 00 0a 00 00 00 f4 01 00 00 8a 02 00 00 14 00 00 00"));
  standard(101, "A");
  CHECK_EQ(standard(104, raw("'A' 02") + std::string(14, '\0')).data, raw("'A' 02 08 10 0a 00 14 00 80 02 e0 01 2b 1a 00 00"));
  CHECK_EQ(standard(104, raw("'A' 03") + std::string(18, '\0')).data,
              raw("'A' 03 08 10 08 00 10 00 00 00 00 00 01 00 01 00 2b 1a 00 00"));
  CHECK_EQ(program.code(104, raw("'A' 00 00 00 01 00 02 00 05 00 00 00 fb ff ff ff") + std::string(12, '\0')), 0);
  CHECK_EQ(window.flags, static_cast<int>(ApiWindow::kMove));
  CHECK_EQ(window.y, -5);
  CHECK_EQ(program.code(106, raw("'A' 00 00 00 01 'Orders' 00"), 68), 0);
  CHECK_EQ(emulator.session.names[ApiName::Window], "Orders");
  // The name ends with the program.
  CHECK_EQ(program.code(21), 0);
  CHECK_EQ(emulator.session.names[ApiName::Window], "");
}

TEST(hllapi_structured_fields) {
  OneSession emulator;
  Program program(emulator), standard(emulator, Layout::Standard, 2ull << 32);
  // The query reply for data management with the name ORDERS and an ID. The
  // emulator selects the ID.
  const Bytes reply = bytes("00 18 81 95 00 00 10 00 10 00 01 01 08 02 \"ORDERS\" 04 01 00 00");
  const std::uint32_t address = emulator.allocate(reply.size());
  std::ranges::copy(reply, emulator.memory(address));
  const auto number = [](std::uint32_t value) {
    return std::string{static_cast<char>(value), static_cast<char>(value >> 8), static_cast<char>(value >> 16),
                       static_cast<char>(value >> 24)};
  };
  const std::string zero = number(0);
  auto opened = program(120, "A" + zero.substr(1) + number(address) + zero + zero);
  CHECK_EQ(opened.code, 0);
  CHECK_EQ(opened.data.substr(8, 2), raw("01 00"));
  CHECK_EQ(emulator.memory(address)[23], 1);
  // The same ID again.
  CHECK_EQ(standard.code(120, "A" + number(address) + zero.substr(2)), 2);

  // The host gets both replies for data management.
  Session3270& terminal = dynamic_cast<Session3270&>(emulator.session.session());
  emulator.session.show("f3 00 07 01 ff ff 03 00 95");
  emulator.session.run();
  CHECK_EQ(emulator.session.sent,
           bytes("88 00 0c 81 95 00 00 40 00 40 00 01 01 00 18 81 95 00 00 10 00 10 00 01 01 08 02 \"ORDERS\" 04 01 00 01 "
                 "IAC EOR"));

  const auto allocated = program(123, number(100) + zero);
  CHECK_EQ(allocated.code, 0);
  const std::string buffer = allocated.data.substr(4);
  std::uint32_t place = 0;
  for (int i = 3; i >= 0; --i) {
    place = place << 8 | static_cast<std::uint8_t>(buffer[static_cast<std::size_t>(i)]);
  }
  std::uint8_t* const memory = emulator.memory(place);
  const auto set_header = [&](const std::string& notation) { std::ranges::copy(bytes(notation), memory); };

  // Write: the record has the ID of the program.
  set_header("00 00 05 00 00 00 00 00 00 05 d0 01 02");
  emulator.session.sent.clear();
  const std::string request = raw("'A' 00 00 00 'S' 00 01 00") + buffer + zero + zero;
  CHECK_EQ(program.code(127, request), 0);
  emulator.session.run();
  CHECK_EQ(emulator.session.sent, bytes("88 00 08 0f 02 00 00 00 01 00 05 d0 01 02 IAC EOR"));

  // Read and wait.
  set_header("00 00 00 00 64 00 00 c0");
  emulator.on_sleep = [&] { emulator.session.show("f3 00 08 0f 02 00 00 00 01 00 04 d0 41 00 04 d0 42"); };
  CHECK_EQ(program.code(126, request), 0);
  emulator.on_sleep = nullptr;
  CHECK_EQ(Bytes(memory, memory + 16), bytes("00 00 08 00 64 00 00 c0 00 04 d0 41 00 04 d0 42"));

  // Read without a wait, with an event.
  std::string later = request;
  later[4] = 'A';
  const auto started = program(126, later);
  CHECK_EQ(started.code, 0);
  CHECK_EQ(started.data.substr(12, 2), raw("01 00"));
  CHECK_EQ(emulator.events.size(), std::size_t{1});
  const std::string query = raw("'A' 00 00 00 'N' 00 00 00 01 00") + std::string(14, '\0');
  CHECK_EQ(program.code(125, query), 38);
  CHECK_EQ(program.code(124, zero + buffer), 41);
  emulator.session.show("f3 00 08 0f 02 00 00 00 01 00 05 d0 43 44");
  emulator.sleep({});
  CHECK_EQ(emulator.events.begin()->second, true);
  const auto done = program(125, query);
  CHECK_EQ(done.code, 0);
  CHECK_EQ(done.data.substr(10, 2), raw("7e 00"));
  CHECK_EQ(done.data.substr(16), raw("14 00 00 00 00 00 00 00"));
  CHECK_EQ(memory[11], 0x43);
  CHECK(emulator.events.empty());
  CHECK_EQ(program.code(125, query), 42);

  // The host selects a device that does not exist.
  emulator.session.sent.clear();
  emulator.session.show("f3 00 08 0f 02 00 00 00 09 00 05 d0 43 44");
  CHECK(!terminal.terminal().devices().next_size(1));

  // The end: a read stays open.
  CHECK_EQ(program.code(126, later), 0);
  CHECK_EQ(program.code(121, raw("'A' 00 00 00 01 00 00 00")), 40);
  CHECK_EQ(program(125, raw("'A' 00 00 00 'W' 00 00 00 00 00") + std::string(14, '\0')).data[20], '\x24');
  CHECK_EQ(program.code(124, zero + buffer), 0);
  CHECK_EQ(program.code(121, raw("'A' 00 00 00 01 00 00 00")), 2);
  CHECK(terminal.terminal().devices().empty());
  const auto sizes = program(122, "A" + std::string(19, '\0'));
  CHECK_EQ(sizes.code, 0);
  CHECK_EQ(sizes.data.substr(4, 8), raw("00 20 00 00 00 ff 00 00"));
}
