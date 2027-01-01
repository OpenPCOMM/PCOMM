// SPDX-License-Identifier: AGPL-3.0-only
// Tests of the characters, the colors, the keys and the text modes.
#include "colors.h"
#include "cp437.h"
#include "key_map.h"
#include "modifier_watch.h"
#include "test.h"
#include "text_mode.h"

using namespace openpcomm;
using namespace openpcomm::dos;

TEST(cp437_changes_each_character_back) {
  for (int i = 1; i < 256; ++i) {
    if (i == 0x7f) {
      continue;
    }
    CHECK_EQ(static_cast<int>(to_cp437(from_cp437(static_cast<std::uint8_t>(i)))), i);
  }
}

TEST(cp437_replaces_other_characters) {
  CHECK_EQ(to_cp437(U'\u00c0'), 'A');
  CHECK_EQ(to_cp437(U'\u00e3'), 'a');
  CHECK_EQ(to_cp437(U'\u20ac'), 'E');
  CHECK_EQ(to_cp437(U'\u0416'), '?');
  CHECK_EQ(to_cp437(U'\0'), ' ');
}

TEST(colors_use_the_palette) {
  auto colors = Appearance::default_colors();
  colors[static_cast<int>(Color::Blue)] = 0x123456;
  const ColorMap map(colors);
  CHECK_EQ(map.palette()[map.code(Color::Blue)], 0x123456u);
  CHECK_EQ(map.code(Color::InputNormal), map.code(Color::Green));
  DisplayCell cell;
  cell.foreground = Color::Red;
  CHECK_EQ(static_cast<int>(map.attribute(cell)), 0x0c);
  cell.reverse = true;
  CHECK_EQ(static_cast<int>(map.attribute(cell)), 0xc0);
  // A VT host can use a color that has no name.
  CHECK_EQ(map.code(rgb_color(0x133557)), map.code(Color::Blue));
}

namespace {

/// Return the function of a BIOS code.
std::optional<Key> key_of(std::uint16_t code, Modifiers modifiers = {},
                          KeyboardType keyboard = KeyboardType::Keyboard3270) {
  KeyboardMap map(keyboard, KeyboardLayout::Standard);
  add_dos_keys(map);
  const Action* action = map.find(chord_of(KeyPress::from_bios(code, modifiers)));
  const Key* key = action == nullptr ? nullptr : std::get_if<Key>(action);
  return key == nullptr ? std::nullopt : std::optional(*key);
}

}  // namespace

TEST(keys_of_the_bios) {
  constexpr Modifiers kShift{.shift = true}, kControl{.control = true}, kAlt{.alt = true};
  CHECK(key_of(0x1c0d) == Key::Enter);
  CHECK(key_of(0xe00d) == Key::Enter);
  CHECK(key_of(0x1c0d, kShift) == Key::NewLine);
  CHECK(key_of(0x3b00) == Key::Pf1);
  CHECK(key_of(0x8600) == Key::Pf12);
  CHECK(key_of(0x5400, kShift) == Key::Pf13);
  CHECK(key_of(0x8800, kShift) == Key::Pf24);
  CHECK(key_of(0x0f00, kShift) == Key::BackTab);
  CHECK(key_of(0x47e0) == Key::Home);
  CHECK(key_of(0x4700) == Key::Home);
  CHECK(key_of(0x77e0, kControl) == Key::Clear);
  CHECK(key_of(0x0000, kControl) == Key::Clear);
  CHECK(key_of(0x49e0) == Key::Pf7);
  CHECK(key_of(0x49e0, kShift) == Key::Pa3);
  CHECK(key_of(0xa200, kAlt) == Key::Pa1);
  CHECK(key_of(0x6600, kControl) == Key::CursorSelect);
  CHECK(key_of(0x9d00, kAlt) == Key::NextWord);
  // The key next to the left Shift key has the code of Shift+F3.
  CHECK(!key_of(0x565c));
  // The numeric keypad types digits with the same scan codes.
  CHECK(!key_of(0x4737));
  CHECK(!key_of(0x4e2b));
}

TEST(keys_of_a_5250_keyboard) {
  constexpr auto k5250 = KeyboardType::Keyboard5250;
  CHECK(key_of(0x49e0, {}, k5250) == Key::RollDown);
  CHECK(key_of(0x4e2b, {}, k5250) == Key::FieldPlus);
  CHECK(!key_of(0x0d2b, {}, k5250));
  CHECK(key_of(0xe00d, {}, k5250) == Key::FieldExit);
  KeyboardMap map(k5250, KeyboardLayout::Standard);
  add_dos_keys(map);
  CHECK(*map.find(chord_of(true)) == Action(Key::FieldExit));
  CHECK_EQ(shortcut(Key::RollUp, map), "Page Down");
  CHECK_EQ(shortcut(Key::Reset, map), "Left Ctrl");
  CHECK_EQ(shortcut(Key::Clear, map), "Ctrl+Home");
}

TEST(modifier_alone) {
  ModifierWatch watch;
  CHECK(!watch.update(ModifierWatch::kAlt));
  CHECK(watch.update(0) == ModifierTap::Alt);
  // A different key at the same time.
  watch.update(ModifierWatch::kLeftControl);
  watch.cancel();
  CHECK(!watch.update(0));
  // Two modifiers at the same time.
  watch.update(ModifierWatch::kRightControl);
  watch.update(ModifierWatch::kRightControl | ModifierWatch::kOther);
  CHECK(!watch.update(ModifierWatch::kRightControl));
  CHECK(!watch.update(0));
}

TEST(text_mode_for_a_size) {
  constexpr TextMode kVga[] = {{25, 80, 1, 0}, {28, 80, 2, 0}, {50, 80, 3, 0}};
  constexpr TextMode kWide[] = {{25, 80, 1, 0}, {50, 80, 3, 0}, {25, 132, 4, 0}, {43, 132, 5, 0}, {60, 132, 6, 0}};
  CHECK_EQ(best_mode(kVga, 25, 80).number, 1);
  CHECK_EQ(best_mode(kVga, 44, 80).number, 3);
  CHECK_EQ(best_mode(kVga, 28, 132).number, 2);
  CHECK_EQ(best_mode(kWide, 28, 132).number, 5);
  CHECK_EQ(best_mode(kWide, 63, 160).number, 6);
}
