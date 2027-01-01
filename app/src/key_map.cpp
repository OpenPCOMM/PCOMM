// SPDX-License-Identifier: AGPL-3.0-only
#include "key_map.h"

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

}  // namespace

Modifiers Modifiers::now() {
  const auto down = [](int key) { return (GetKeyState(key) & 0x8000) != 0; };
  return {.shift = down(VK_SHIFT), .control = down(VK_CONTROL), .alt = down(VK_MENU)};
}

std::optional<Key> find_key(UINT virtual_key, Modifiers modifiers) {
  if (virtual_key >= VK_F1 && virtual_key <= VK_F12 && (modifiers == kPlain || modifiers == kShift)) {
    const int first = static_cast<int>(modifiers.shift ? Key::Pf13 : Key::Pf1);
    return static_cast<Key>(first + static_cast<int>(virtual_key - VK_F1));
  }
  for (const Binding& binding : kBindings) {
    if (binding.virtual_key == virtual_key && binding.modifiers == modifiers) {
      return binding.key;
    }
  }
  return std::nullopt;
}

}  // namespace openpcomm
