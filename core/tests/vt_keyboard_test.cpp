// SPDX-License-Identifier: AGPL-3.0-only
// The expected bytes are from chapters 3 and 4 of the VT220 Programmer
// Reference Manual.
#include "openpcomm/vt_keyboard.h"

#include <string>

#include "host_script.h"
#include "test.h"

using namespace openpcomm;
using test::bytes;

namespace {

/// Move a number of places forward in the type Key.
Key after(Key first, int count) { return static_cast<Key>(static_cast<int>(first) + count); }

}  // namespace

TEST(vt_cursor_keys) {
  VtKeyboard k;
  const Key keys[] = {Key::Up, Key::Down, Key::Right, Key::Left};
  for (int i = 0; i < 4; ++i) {
    const std::string letter(1, static_cast<char>('A' + i));
    k.modes = {};
    CHECK_EQ(k.key(keys[i]), bytes("1B '[" + letter + "'"));
    k.modes.eight_bit_controls = true;
    CHECK_EQ(k.key(keys[i]), bytes("9B '" + letter + "'"));
    k.modes.application_cursor = true;
    CHECK_EQ(k.key(keys[i]), bytes("8F '" + letter + "'"));
    // A VT100 has no 8-bit controls.
    k.modes.level = VtKeyboard::Level::Vt100;
    CHECK_EQ(k.key(keys[i]), bytes("1B 'O" + letter + "'"));
    k.modes.level = VtKeyboard::Level::Vt52;
    CHECK_EQ(k.key(keys[i]), bytes("1B '" + letter + "'"));
  }
}

TEST(vt_keypad) {
  VtKeyboard k;
  constexpr struct {
    Key key;
    char numeric, letter;
  } kKeys[] = {{Key::KeypadMinus, '-', 'm'}, {Key::KeypadComma, ',', 'l'}, {Key::KeypadPeriod, '.', 'n'},
               {Key::KeypadEnter, '\r', 'M'}, {Key::Keypad0, '0', 'p'},    {Key::Keypad5, '5', 'u'},
               {Key::Keypad9, '9', 'y'}};
  for (const auto& item : kKeys) {
    const std::string letter(1, item.letter);
    k.modes = {};
    CHECK_EQ(k.key(item.key), Bytes{static_cast<std::uint8_t>(item.numeric)});
    k.modes.application_keypad = true;
    CHECK_EQ(k.key(item.key), bytes("1B 'O" + letter + "'"));
    k.modes.level = VtKeyboard::Level::Vt52;
    CHECK_EQ(k.key(item.key), bytes("1B '?" + letter + "'"));
  }
  k.modes = {};
  for (int i = 0; i < 4; ++i) {
    const std::string letter(1, static_cast<char>('P' + i));
    k.modes.level = VtKeyboard::Level::Vt200;
    CHECK_EQ(k.key(after(Key::KeypadPf1, i)), bytes("1B 'O" + letter + "'"));
    k.modes.level = VtKeyboard::Level::Vt52;
    CHECK_EQ(k.key(after(Key::KeypadPf1, i)), bytes("1B '" + letter + "'"));
  }
}

TEST(vt_function_and_editing_keys) {
  VtKeyboard k;
  const char* const numbers[] = {"17", "18", "19", "20", "21", "23", "24", "25",
                                 "26", "28", "29", "31", "32", "33", "34"};
  for (int i = 0; i < 15; ++i) {
    CHECK_EQ(k.key(after(Key::F6, i)), bytes("1B '[" + std::string(numbers[i]) + "~'"));
  }
  CHECK_EQ(k.key(Key::F5), Bytes{});
  CHECK_EQ(k.key(Key::Help), k.key(Key::F15));
  const Key editing[] = {Key::Find, Key::Insert, Key::Delete, Key::Select, Key::PreviousScreen, Key::NextScreen};
  for (int i = 0; i < 6; ++i) {
    CHECK_EQ(k.key(editing[i]), bytes("1B '[" + std::to_string(i + 1) + "~'"));
  }
  // A VT100 has none of these keys, but F11 to F13 send controls.
  k.modes.level = VtKeyboard::Level::Vt100;
  CHECK_EQ(k.key(Key::Find), Bytes{});
  CHECK_EQ(k.key(Key::F10), Bytes{});
  CHECK_EQ(k.key(Key::F11), bytes("1B"));
  CHECK_EQ(k.key(Key::F12), bytes("08"));
  CHECK_EQ(k.key(Key::F13), bytes("0A"));
}

TEST(vt_main_keys) {
  VtKeyboard k;
  CHECK_EQ(k.key(Key::Enter), bytes("0D"));
  CHECK_EQ(k.key(Key::Backspace), bytes("7F"));
  CHECK_EQ(k.key(Key::Tab), bytes("09"));
  k.modes.new_line = true;
  k.modes.backspace_is_delete = false;
  CHECK_EQ(k.key(Key::Enter), bytes("0D 0A"));
  CHECK_EQ(k.key(Key::KeypadEnter), bytes("0D 0A"));
  CHECK_EQ(k.key(Key::Backspace), bytes("08"));
}

TEST(vt_control_characters) {
  CHECK_EQ(static_cast<int>(*vt_control(U'a')), 0x01);
  CHECK_EQ(static_cast<int>(*vt_control(U'Z')), 0x1a);
  CHECK_EQ(static_cast<int>(*vt_control(U' ')), 0x00);
  CHECK_EQ(static_cast<int>(*vt_control(U'2')), 0x00);
  for (int i = 3; i <= 7; ++i) {
    CHECK_EQ(static_cast<int>(*vt_control(static_cast<char32_t>(U'0' + i))), 0x18 + i);
  }
  CHECK_EQ(static_cast<int>(*vt_control(U'8')), 0x7f);
  CHECK_EQ(static_cast<int>(*vt_control(U'?')), 0x1f);
  CHECK(!vt_control(U'9'));
}

TEST(vt_encodings) {
  CHECK_EQ(*vt_encode(VtEncoding::DecMultinational, U'é'), bytes("E9"));
  CHECK_EQ(*vt_encode(VtEncoding::DecMultinational, U'Œ'), bytes("D7"));
  CHECK(!vt_encode(VtEncoding::DecMultinational, U'×'));
  CHECK_EQ(*vt_encode(VtEncoding::Latin1, U'×'), bytes("D7"));
  CHECK(!vt_encode(VtEncoding::Latin1, U'€'));
  CHECK_EQ(*vt_encode(VtEncoding::Latin9, U'€'), bytes("A4"));
  CHECK_EQ(*vt_encode(VtEncoding::Utf8, U'€'), bytes("E2 82 AC"));
  CHECK(!vt_encode(VtEncoding::Ascii, U'é'));
  CHECK(!vt_encode(VtEncoding::DecMultinational, 0xfffd));
  // Each character that a set can show also goes back to the same code.
  for (const VtEncoding set : {VtEncoding::DecMultinational, VtEncoding::Latin1, VtEncoding::Latin9}) {
    for (int code = 0xa0; code < 0x100; ++code) {
      const char32_t character = vt_decode(set, static_cast<std::uint8_t>(code));
      CHECK(character == 0xfffd || *vt_encode(set, character) == Bytes{static_cast<std::uint8_t>(code)});
    }
  }
}

TEST(vt_compose) {
  CHECK_EQ(static_cast<int>(*VtCompose::find(U'e', U'\'')), 0xe9);
  CHECK_EQ(static_cast<int>(*VtCompose::find(U'\'', U'e')), 0xe9);
  CHECK_EQ(static_cast<int>(*VtCompose::find(U'a', U'e')), 0xe6);
  CHECK_EQ(static_cast<int>(*VtCompose::find(U'A', U'E')), 0xc6);
  CHECK_EQ(static_cast<int>(*VtCompose::find(U'c', U'o')), 0xa9);
  CHECK(!VtCompose::find(U'q', U'q'));
  VtCompose c;
  CHECK(!c.active());
  c.start();
  CHECK(!c.type(U'"'));
  CHECK(c.active());
  CHECK_EQ(static_cast<int>(*c.type(U'u')), 0xfc);
  CHECK(!c.active());
  c.start();
  c.type(U'q');
  CHECK_EQ(static_cast<int>(*c.type(U'q')), 0);
}

TEST(vt_user_defined_keys) {
  VtKeyboard k;
  VtUserKeys& user = k.user_keys;
  user.load("17/48656C6c6f;34/0D", true, false);
  CHECK_EQ(k.key(Key::UserF6), bytes("'Hello'"));
  CHECK_EQ(k.key(Key::UserF20), bytes("0D"));
  CHECK_EQ(k.key(Key::UserF7), Bytes{});
  // An error stops the load. The keys before it stay.
  user.load("18/41;19/4;20/42", false, false);
  CHECK_EQ(k.key(Key::UserF7), bytes("'A'"));
  CHECK_EQ(k.key(Key::UserF9), Bytes{});
  for (const char* bad : {"22/41", "/41", "0/41", "177/41", "x/41", "18/4G", "18"}) {
    user.load(bad, false, false);
  }
  CHECK_EQ(k.key(Key::UserF6), bytes("'Hello'"));
  // A VT100 does not have these texts.
  k.modes.level = VtKeyboard::Level::Vt100;
  CHECK_EQ(k.key(Key::UserF6), Bytes{});
  k.modes.level = VtKeyboard::Level::Vt200;
  // The lock stops each change until the user unlocks the keys.
  user.load("17/42", false, true);
  user.load("17/43", true, false);
  CHECK(user.locked());
  CHECK_EQ(k.key(Key::UserF6), bytes("'B'"));
  user.unlock();
  user.load("", true, false);
  CHECK_EQ(k.key(Key::UserF6), Bytes{});
}

TEST(vt_user_defined_keys_space) {
  // The example of the manual: F6 has 120 bytes, F7 has 110 and F8 has 20.
  const auto text = [](int count) {
    std::string out;
    for (int i = 0; i < count; ++i) out += "41";
    return out;
  };
  VtUserKeys user;
  user.load("17/" + text(120) + ";18/" + text(110) + ";19/" + text(20), true, false);
  const std::string change = "19/" + text(40) + ";17/41;18/41";
  user.load(change, false, false);
  CHECK_EQ(user.text(8).size(), 0u);
  CHECK_EQ(user.text(6).size(), 120u);
  user.load(change, true, false);
  CHECK_EQ(user.text(8).size(), 40u);
  CHECK_EQ(user.text(6).size(), 1u);
  user.load("17/" + text(257), true, false);
  CHECK_EQ(user.text(6).size(), 0u);
}
