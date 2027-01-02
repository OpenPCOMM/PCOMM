// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/keyboard_map.h"

#include <set>

#include "test.h"

using namespace openpcomm;

namespace {

/// Return the text of the function of a key, or an empty text.
std::string at(const KeyboardMap& map, std::string_view chord) {
  const Action* action = map.find(parse_chord(chord));
  return action == nullptr ? "" : action_text(*action);
}

}  // namespace

TEST(names_of_keys) {
  for (int i = 0; i <= static_cast<int>(kLastKey); ++i) {
    const auto key = static_cast<Key>(i);
    CHECK(key_from_name(name_from_key(key)) == key);
  }
}

TEST(action_names_are_unique_and_go_both_ways) {
  std::set<std::string_view> names;
  for (const NamedAction& item : named_actions()) {
    CHECK(names.insert(item.name).second);
    CHECK_EQ(function_from_name(item.name) == item.function, true);
    CHECK(item.keyboards != 0 && !item.label.empty());
  }
}

TEST(short_names_of_keys_go_both_ways) {
  for (const NamedAction& item : named_actions()) {
    if (const Key* key = std::get_if<Key>(&item.function)) {
      const std::string name = short_key_name(*key);
      CHECK(parse_action(name) == Action(*key));
    }
  }
  CHECK_EQ(short_key_name(Key::Tab), "[tab]");
  CHECK_EQ(short_key_name(Key::Enter), "[enter]");
  CHECK_EQ(short_key_name(Key::Insert), "[insert]");
  CHECK_EQ(short_key_name(Key::RollUp), "[pagedn]");
}

TEST(action_names_of_other_programs) {
  CHECK_EQ(parse_action("[Field -]") == Action(Key::FieldMinus), true);
  CHECK_EQ(parse_action("[edit copy]") == Action(Command::Copy), true);
  CHECK_EQ(parse_action("[edit-copy]") == Action(Command::Copy), true);
  CHECK_EQ(parse_action(" [PF24] ") == Action(Key::Pf24), true);
  CHECK_EQ(parse_action("[vt user f20]") == Action(Key::UserF20), true);
  CHECK_EQ(parse_action("[vt numpad 0]") == Action(Key::Keypad0), true);
  CHECK_EQ(parse_action("[eraseeof]") == Action(Key::EraseEndOfField), true);
  CHECK_EQ(parse_action("[none]") == Action(), true);
  CHECK_EQ(action_text(parse_action("[pf25]")), "[pf25]");
  CHECK_EQ(std::holds_alternative<UnknownAction>(parse_action("[color red]")), true);
}

TEST(action_text_and_characters) {
  const auto typed = [](std::string_view text) {
    const Action action = parse_action(text, true);
    const auto* type = std::get_if<TypeText>(&action);
    return type == nullptr ? std::string("?") : type->text;
  };
  CHECK_EQ(typed("'s'"), "s");
  CHECK_EQ(typed("'''"), "'");
  CHECK_EQ(typed("ansi 5b"), "[");
  CHECK_EQ(typed("ansi ac"), "\u00ac");
  CHECK_EQ(typed("ansi 80"), "\u20ac");
  CHECK_EQ(typed("ansi 100"), "?");
  CHECK_EQ(typed("\"ls#M"), "ls\r");
  CHECK_EQ(typed("\"50##\""), "50#");
  // The text in a file gives the same action again.
  for (const std::string text : {"a", "\"", "#", "\x1b[1m", "50 # \x7f", "'"}) {
    CHECK_EQ(typed(action_text(TypeText{text}, true)), text);
  }
  // Only a VT keyboard has control characters.
  CHECK_EQ(parse_action("\"C#M\"") == Action(TypeText{"C#M"}), true);
  CHECK_EQ(action_text(TypeText{"C#M"}), "\"C#M\"");
  CHECK_EQ(action_text(parse_action("macro  SEND")), "macro SEND");
}

TEST(keyboard_scan_codes) {
  // The numbers are the ones in the public documents for the 104-key keyboard.
  CHECK_EQ(key_name(key_position(0x1e, false)), "A");
  CHECK_EQ(key_name(key_position(0x35, false)), "/");
  CHECK_EQ(key_name(key_position(0x35, true)), "Keypad /");
  CHECK_EQ(key_name(key_position(0x1c, true)), "Keypad Enter");
  CHECK_EQ(key_name(key_position(0x1d, true)), "Right Ctrl");
  CHECK_EQ(key_name(key_position(0x44, false)), "F10");
  CHECK_EQ(key_name(key_position(0x58, false)), "F12");
  CHECK_EQ(key_name(key_position(0x1b, false)), "]");
  CHECK_EQ(key_name(key_position(0x0e, false)), "Backspace");
  CHECK_EQ(key_position(0x7f, false), 0);
  // The user cannot change Shift, Alt and Num Lock.
  CHECK_EQ(key_name(key_position(0x2a, false)), "");
  CHECK_EQ(key_name(key_position(0x38, true)), "");
  CHECK_EQ(key_name(key_position(0x45, true)), "");
  CHECK_EQ(letter_position('C'), 48);
  std::set<std::string> names;
  for (const std::uint8_t position : key_positions()) {
    CHECK(names.insert(key_name(position)).second);
  }
}

TEST(keyboard_chord_names) {
  for (const std::string text : {"KEY43", "S-KEY7", "C-S-KEY75", "C-A-S-KEY112", "N-KEY104"}) {
    CHECK_EQ(chord_text(parse_chord(text)), text);
  }
  CHECK_EQ(chord_name(parse_chord("s-c-key112")), "Ctrl+Shift+F1");
  CHECK_EQ(parse_chord("X-KEY1").position, 0);
  CHECK_EQ(parse_chord("KEY").position, 0);
  CHECK_EQ(parse_chord("KEY300").position, 0);
}

TEST(keyboard_layouts_have_only_known_functions) {
  for (const auto type : {KeyboardType::Keyboard3270, KeyboardType::Keyboard5250, KeyboardType::KeyboardVt}) {
    for (const auto layout : {KeyboardLayout::Standard, KeyboardLayout::Classic, KeyboardLayout::Combined}) {
      const KeyboardMap map(type, layout);
      CHECK(map.find({0}) == nullptr);
      int count = 0;
      for (const std::uint8_t position : key_positions()) {
        for (int bits = 0; bits < 8; ++bits) {
          const KeyChord chord{position, (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0};
          const Action* action = map.find(chord);
          count += action != nullptr;
          CHECK(action == nullptr || !std::holds_alternative<UnknownAction>(*action));
        }
      }
      CHECK(count > 60);
    }
  }
}

TEST(keyboard_layouts) {
  const KeyboardMap standard(KeyboardType::Keyboard3270, KeyboardLayout::Standard);
  CHECK_EQ(at(standard, "KEY43"), "[enter]");
  CHECK_EQ(at(standard, "KEY85"), "[pf7]");
  CHECK_EQ(at(standard, "S-KEY123"), "[pf24]");
  CHECK_EQ(at(standard, "C-KEY48"), "[edit-copy]");
  const KeyboardMap classic(KeyboardType::Keyboard3270, KeyboardLayout::Classic);
  CHECK_EQ(at(classic, "KEY43"), "[newline]");
  CHECK_EQ(at(classic, "KEY64"), "[enter]");
  CHECK_EQ(at(classic, "KEY85"), "");
  CHECK_EQ(at(classic, "C-KEY48"), "");
  const KeyboardMap as400(KeyboardType::Keyboard5250, KeyboardLayout::Standard);
  CHECK_EQ(at(as400, "KEY64"), "[field exit]");
  CHECK_EQ(at(as400, "KEY85"), "[roll down]");
  // The combined layout is the same for the two types of sessions.
  CHECK_EQ(at({KeyboardType::Keyboard3270, KeyboardLayout::Combined}, "KEY106"), "[field +]");
  CHECK_EQ(at({KeyboardType::Keyboard5250, KeyboardLayout::Combined}, "S-KEY85"), "[pa3]");
  const KeyboardMap vt(KeyboardType::KeyboardVt, KeyboardLayout::Standard);
  CHECK_EQ(at(vt, "KEY112"), "[vt pf1]");
  CHECK_EQ(at(vt, "N-KEY91"), "[vt numpad 7]");
  CHECK_EQ(at(vt, "KEY91"), "[vt find]");
  CHECK_EQ(at(vt, "C-S-KEY112"), "[vt user f11]");
  // The host gets these control characters.
  CHECK_EQ(at(vt, "C-KEY48"), "");
  // Arabic and Hebrew use Alt+Enter for the direction of the screen.
  CHECK_EQ(at(standard, "A-KEY43"), "[fullscreen]");
  CHECK_EQ(at(vt, "A-KEY43"), "[fullscreen]");
  CHECK_EQ(at({KeyboardType::Keyboard5250, KeyboardLayout::Standard, true}, "A-KEY43"), "[screen reverse]");
}

TEST(keyboard_file) {
  const std::string text =
      "[Profile]\r\nid=KMP\r\nDescription=Mine\r\n[KEYBOARD]\r\nS-KEY7=ansi ac\r\nKEY43=[enter]\r\n"
      "A-KEY32=macro SEND\r\nKEY50=[color red]\r\nKEY200=[enter]\r\nKEY112=[pf1]\r\n";
  const IniFile file(text);
  KeyboardMap map = KeyboardMap::read(file, KeyboardType::Keyboard3270);
  CHECK_EQ(map.layout() == KeyboardLayout::Classic, true);
  CHECK_EQ(at(map, "KEY43"), "[enter]");
  CHECK_EQ(at(map, "A-KEY32"), "macro SEND");
  CHECK_EQ(at(map, "S-KEY7"), "\"\u00ac\"");
  // KEY112 has the function of the layout, thus it is not a change.
  CHECK_EQ(map.changes().size(), 4u);

  map.set(parse_chord("KEY112"), Key::Help);
  map.set(parse_chord("KEY113"), {});
  CHECK_EQ(chord_name(map.find_chord(Key::Help)), "F1");
  CHECK_EQ(map.find_chord(Key::Pf1).position, 0);
  CHECK_EQ(chord_name(map.find_chord(Key::Pf13)), "Shift+F1");
  map.reset(parse_chord("A-KEY32"));
  const std::string out = map.to_file(file).text();
  CHECK_EQ(out,
           "[Profile]\r\nid=KMP\r\nDescription=Mine\r\n[KEYBOARD]\r\nS-KEY7=ansi ac\r\nKEY43=[enter]\r\n"
           "KEY50=[color red]\r\nKEY200=[enter]\r\nKEY112=[help]\r\nKEY113=[none]\r\n[OpenPCOMM]\r\nLayout=Classic\r\n");
  CHECK_EQ(KeyboardMap::read(IniFile(out), KeyboardType::Keyboard3270) == map, true);
  CHECK_EQ(at(map, "KEY113"), "");
}

TEST(keyboard_file_of_this_program) {
  KeyboardMap map(KeyboardType::KeyboardVt, KeyboardLayout::Standard);
  map.set(parse_chord("C-KEY17"), TypeText{"\x1b#"});
  map.set(parse_chord("N-KEY91"), TypeText{"7"});
  const KeyboardMap again = KeyboardMap::read(IniFile(map.to_file().text()), KeyboardType::KeyboardVt);
  CHECK_EQ(again == map, true);
  map.set(parse_chord("N-KEY91"), Key::Keypad7);
  CHECK_EQ(map.changes().size(), 1u);
}
