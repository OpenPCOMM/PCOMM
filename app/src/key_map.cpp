// SPDX-License-Identifier: AGPL-3.0-only
#include "key_map.h"

#include <span>

namespace openpcomm {

namespace {

constexpr Modifiers kPlain{}, kShift{.shift = true}, kControl{.control = true}, kAlt{.alt = true};

/// One line of the table.
struct Binding {
  UINT virtual_key;
  Modifiers modifiers;
  Key key;
};

// docs/session-window.md has the same table for the user.
constexpr Binding kBindings[] = {
    {VK_RETURN, kPlain, Key::Enter},
    {VK_RETURN, kShift, Key::NewLine},
    {VK_ESCAPE, kPlain, Key::Attention},
    {VK_ESCAPE, kShift, Key::SysReq},
    {VK_PAUSE, kPlain, Key::Clear},
    {VK_TAB, kPlain, Key::Tab},
    {VK_TAB, kShift, Key::BackTab},
    {VK_BACK, kPlain, Key::Backspace},
    {VK_INSERT, kPlain, Key::Insert},
    {VK_INSERT, kShift, Key::Duplicate},
    {VK_INSERT, kAlt, Key::Pa1},
    {VK_HOME, kPlain, Key::Home},
    {VK_HOME, kShift, Key::FieldMark},
    {VK_HOME, kAlt, Key::Pa2},
    {VK_PRIOR, kPlain, Key::Pa1},
    {VK_PRIOR, kAlt, Key::Pa3},
    {VK_NEXT, kPlain, Key::Pa2},
    {VK_DELETE, kPlain, Key::Delete},
    {VK_END, kPlain, Key::EraseEndOfField},
    {VK_END, kAlt, Key::EraseInput},
    {VK_UP, kPlain, Key::Up},
    {VK_DOWN, kPlain, Key::Down},
    {VK_LEFT, kPlain, Key::Left},
    {VK_RIGHT, kPlain, Key::Right},
    {VK_F3, kControl, Key::CursorSelect},
};

// These keys have a different function for a 5250 display.
constexpr Binding kBindings5250[] = {
    {VK_PRIOR, kPlain, Key::RollDown},
    {VK_NEXT, kPlain, Key::RollUp},
    {VK_ADD, kPlain, Key::FieldPlus},
    {VK_SUBTRACT, kPlain, Key::FieldMinus},
    {VK_F1, kAlt, Key::Help},
    {'P', kControl, Key::Print},
};

// A VT keyboard shares no keys with the others, thus it has a full table.
constexpr Binding kBindingsVt[] = {
    {VK_RETURN, kPlain, Key::Enter},
    {kKeypadReturn, kPlain, Key::KeypadEnter},
    {VK_ESCAPE, kPlain, Key::Escape},
    {VK_TAB, kPlain, Key::Tab},
    {VK_TAB, kShift, Key::BackTab},
    {VK_BACK, kPlain, Key::Backspace},
    {VK_UP, kPlain, Key::Up},
    {VK_DOWN, kPlain, Key::Down},
    {VK_LEFT, kPlain, Key::Left},
    {VK_RIGHT, kPlain, Key::Right},
    // The editing keys are at the same places as on a VT220.
    {VK_HOME, kPlain, Key::Find},
    {VK_INSERT, kPlain, Key::Insert},
    {VK_DELETE, kPlain, Key::Delete},
    {VK_END, kPlain, Key::Select},
    {VK_PRIOR, kPlain, Key::PreviousScreen},
    {VK_NEXT, kPlain, Key::NextScreen},
    {VK_F1, kPlain, Key::KeypadPf1},
    {VK_F2, kPlain, Key::KeypadPf2},
    {VK_F3, kPlain, Key::KeypadPf3},
    {VK_F4, kPlain, Key::KeypadPf4},
    {VK_PAUSE, kPlain, Key::HoldScreen},
    // These two keys are for local editing.
    {VK_END, kShift, Key::EditMode},
    {VK_DELETE, kShift, Key::EraseInput},
    {VK_CANCEL, kControl, Key::Break},
    {VK_F1, kAlt, Key::Compose},
    {VK_F2, kAlt, Key::Answerback},
    {VK_SUBTRACT, kPlain, Key::KeypadMinus},
    {VK_ADD, kPlain, Key::KeypadComma},
    {VK_DECIMAL, kPlain, Key::KeypadPeriod},
};

/// Find the function of a key in one table.
std::optional<Key> find_binding(std::span<const Binding> table, UINT virtual_key, Modifiers modifiers) {
  for (const Binding& binding : table) {
    if (binding.virtual_key == virtual_key && binding.modifiers == modifiers) {
      return binding.key;
    }
  }
  return std::nullopt;
}

/// Return a key from a group that is in order on the PC keyboard.
/// @param first  The function of the first key of the group.
/// @param place  The place of the key in the group, from 0.
Key key_at(Key first, UINT place) { return static_cast<Key>(static_cast<UINT>(first) + place); }

/// Return the function of a PC key for a VT terminal. F5 to F12 are the same
/// keys on the terminal. Ctrl gives F11 to F20, and Shift gives the text that
/// the host defined.
std::optional<Key> find_key_vt(UINT virtual_key, Modifiers modifiers) {
  if (virtual_key >= VK_NUMPAD0 && virtual_key <= VK_NUMPAD9 && modifiers == kPlain) {
    return key_at(Key::Keypad0, virtual_key - VK_NUMPAD0);
  }
  if (virtual_key >= VK_F1 && virtual_key <= VK_F12 && !modifiers.alt) {
    const UINT place = virtual_key - VK_F1;
    if (modifiers.control && place < 10) {
      return key_at(modifiers.shift ? Key::UserF11 : Key::F11, place);
    }
    if (!modifiers.control && place >= 4) {
      return key_at(modifiers.shift ? Key::UserF1 : Key::F1, place);
    }
  }
  return find_binding(kBindingsVt, virtual_key, modifiers);
}

}  // namespace

Modifiers Modifiers::now() {
  const auto down = [](int key) { return (GetKeyState(key) & 0x8000) != 0; };
  return {.shift = down(VK_SHIFT), .control = down(VK_CONTROL), .alt = down(VK_MENU)};
}

std::optional<Key> find_key(UINT virtual_key, Modifiers modifiers, KeyboardType keyboard) {
  if (keyboard == KeyboardType::KeyboardVt) {
    return find_key_vt(virtual_key, modifiers);
  }
  if (virtual_key == kKeypadReturn) {
    virtual_key = VK_RETURN;
  }
  if (virtual_key >= VK_F1 && virtual_key <= VK_F12 && (modifiers == kPlain || modifiers == kShift)) {
    const int first = static_cast<int>(modifiers.shift ? Key::Pf13 : Key::Pf1);
    return static_cast<Key>(first + static_cast<int>(virtual_key - VK_F1));
  }
  if (keyboard == KeyboardType::Keyboard5250) {
    if (const auto key = find_binding(kBindings5250, virtual_key, modifiers)) {
      return key;
    }
  }
  return find_binding(kBindings, virtual_key, modifiers);
}

std::optional<Key> control_key(bool right, KeyboardType keyboard) {
  if (keyboard == KeyboardType::KeyboardVt) {
    return std::nullopt;
  }
  if (!right) {
    return Key::Reset;
  }
  return keyboard == KeyboardType::Keyboard5250 ? Key::FieldExit : Key::Enter;
}

}  // namespace openpcomm
