// SPDX-License-Identifier: AGPL-3.0-only
#include "key_map.h"

#include <iterator>

namespace openpcomm::dos {

namespace {

constexpr Modifiers kPlain{}, kShift{.shift = true}, kControl{.control = true}, kAlt{.alt = true};

/// One line of a table.
struct Binding {
  std::uint8_t scan;
  Modifiers modifiers;
  Key key;
  const char* name;  ///< The name of the PC key for the user.
  /// The character, for a key that has the same scan code as a digit.
  std::uint8_t character = 0;
};

// The BIOS has no code for the Pause key, thus Clear uses a different key
// than in the Windows program. Ctrl+Pause has the code 0.
constexpr Binding kBindings[] = {
    {0x1c, kPlain, Key::Enter, "Enter", '\r'},
    {0xe0, kPlain, Key::Enter, "Keypad Enter", '\r'},
    {0x1c, kShift, Key::NewLine, "Shift+Enter", '\r'},
    {scan::kEscape, kPlain, Key::Attention, "Esc"},
    {scan::kEscape, kShift, Key::SysReq, "Shift+Esc"},
    {0x77, kControl, Key::Clear, "Ctrl+Home"},
    {0x00, kControl, Key::Clear, "Ctrl+Pause"},
    {scan::kTab, kPlain, Key::Tab, "Tab"},
    {scan::kTab, kShift, Key::BackTab, "Shift+Tab"},
    {scan::kBackspace, kPlain, Key::Backspace, "Backspace"},
    {0x52, kPlain, Key::Insert, "Insert"},
    {0x52, kShift, Key::Duplicate, "Shift+Insert"},
    {0xa2, kAlt, Key::Pa1, "Alt+Insert"},
    {scan::kHome, kPlain, Key::Home, "Home"},
    {scan::kHome, kShift, Key::FieldMark, "Shift+Home"},
    {0x97, kAlt, Key::Pa2, "Alt+Home"},
    {scan::kPageUp, kPlain, Key::Pa1, "Page Up"},
    {0x99, kAlt, Key::Pa3, "Alt+Page Up"},
    {scan::kPageDown, kPlain, Key::Pa2, "Page Down"},
    {scan::kDelete, kPlain, Key::Delete, "Delete"},
    {scan::kEnd, kPlain, Key::EraseEndOfField, "End"},
    {0x9f, kAlt, Key::EraseInput, "Alt+End"},
    {scan::kUp, kPlain, Key::Up, "Up"},
    {scan::kDown, kPlain, Key::Down, "Down"},
    {scan::kLeft, kPlain, Key::Left, "Left"},
    {scan::kRight, kPlain, Key::Right, "Right"},
    {0x60, kControl, Key::CursorSelect, "Ctrl+F3"},
};

// These keys have a different function for a 5250 display.
constexpr Binding kBindings5250[] = {
    {scan::kPageUp, kPlain, Key::RollDown, "Page Up"},
    {scan::kPageDown, kPlain, Key::RollUp, "Page Down"},
    {0x4e, kPlain, Key::FieldPlus, "Keypad +", '+'},
    {0x4a, kPlain, Key::FieldMinus, "Keypad -", '-'},
    {0x68, kAlt, Key::Help, "Alt+F1"},
    {0x19, kControl, Key::Print, "Ctrl+P"},
};

/// Scan codes that follow each other, for PF keys that follow each other.
struct FunctionKeys {
  std::uint8_t scan;
  int count;
  Key first;
};
constexpr FunctionKeys kFunctionKeys[] = {
    {0x3b, 10, Key::Pf1}, {0x85, 2, Key::Pf11}, {0x54, 10, Key::Pf13}, {0x87, 2, Key::Pf23}};

constexpr KeyName kNames3270[] = {
    {Key::Enter, "&Enter"}, {Key::Clear, "&Clear"}, {Key::Reset, "&Reset"}, {Key::Attention, "&Attn"},
    {Key::SysReq, "&SysReq"}, {Key::Pa1, "PA&1"}, {Key::Pa2, "PA&2"}, {Key::Pa3, "PA&3"},
    {Key::EraseEndOfField, "Erase to end of &field"}, {Key::EraseInput, "Erase &input"},
    {Key::Duplicate, "&Dup"}, {Key::FieldMark, "Field &mark"}, {Key::CursorSelect, "Cursor se&lect"}};
constexpr KeyName kNames5250[] = {
    {Key::Enter, "&Enter"}, {Key::Clear, "&Clear"}, {Key::Reset, "&Reset"}, {Key::Attention, "&Attn"},
    {Key::SysReq, "&SysReq"}, {Key::FieldExit, "Field e&xit"}, {Key::FieldPlus, "Field &plus"},
    {Key::FieldMinus, "Field &minus"}, {Key::Help, "&Help"}, {Key::Print, "Prin&t"}, {Key::RollUp, "Roll &up"},
    {Key::RollDown, "Roll d&own"}, {Key::Pa1, "PA&1"}, {Key::Pa2, "PA&2"}, {Key::Pa3, "PA&3"},
    {Key::EraseEndOfField, "Erase to end of &field"}, {Key::EraseInput, "Erase &input"}, {Key::Duplicate, "&Dup"},
    {Key::TestRequest, "Test re&quest"}};

/// Return true if a line of a table is for a key. A key that types a
/// character does not have its other function: the numeric keypad gives the
/// digit 7 with the scan code of Home.
bool matches(const Binding& binding, const KeyPress& press) {
  return binding.scan == press.scan && binding.modifiers == press.modifiers &&
         (binding.character != 0 ? binding.character == press.character : press.character < 0x20 || press.character == 0x7f);
}

/// Return the table that has the keys for one type of keyboard only.
std::span<const Binding> special_keys(KeyboardType keyboard) {
  return keyboard == KeyboardType::Keyboard5250 ? std::span<const Binding>(kBindings5250) : std::span<const Binding>();
}

}  // namespace

std::optional<Key> find_key(const KeyPress& press, KeyboardType keyboard) {
  for (const FunctionKeys& keys : kFunctionKeys) {
    if (press.character == 0 && press.scan >= keys.scan && press.scan < keys.scan + keys.count) {
      return static_cast<Key>(static_cast<int>(keys.first) + press.scan - keys.scan);
    }
  }
  for (const auto table : {special_keys(keyboard), std::span<const Binding>(kBindings)}) {
    for (const Binding& binding : table) {
      if (matches(binding, press)) {
        return binding.key;
      }
    }
  }
  return std::nullopt;
}

Key control_key(bool right, KeyboardType keyboard) {
  if (!right) {
    return Key::Reset;
  }
  return keyboard == KeyboardType::Keyboard5250 ? Key::FieldExit : Key::Enter;
}

std::span<const KeyName> key_names(KeyboardType keyboard) {
  return keyboard == KeyboardType::Keyboard5250 ? std::span<const KeyName>(kNames5250)
                                                : std::span<const KeyName>(kNames3270);
}

std::string shortcut(Key key, KeyboardType keyboard) {
  if (key == control_key(false, keyboard)) {
    return "Left Ctrl";
  }
  for (const auto table : {special_keys(keyboard), std::span<const Binding>(kBindings)}) {
    for (const Binding& binding : table) {
      // A key of the special table hides the usual function of the key.
      const KeyPress press{binding.scan, binding.character, binding.modifiers};
      if (binding.key == key && find_key(press, keyboard) == key) {
        return binding.name;
      }
    }
  }
  return key == control_key(true, keyboard) ? "Right Ctrl" : "";
}

}  // namespace openpcomm::dos
