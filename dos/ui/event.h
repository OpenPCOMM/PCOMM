// SPDX-License-Identifier: AGPL-3.0-only
// The events of the keyboard and the mouse.
#pragma once

#include <cstdint>
#include <variant>

#include "openpcomm/keyboard.h"

namespace openpcomm::dos {

/// The Shift, Ctrl and Alt keys that are down.
struct Modifiers {
  bool shift = false;
  bool control = false;
  bool alt = false;
  bool operator==(const Modifiers&) const = default;
};

/// A key from the BIOS.
struct KeyPress {
  std::uint8_t scan = 0;       ///< The scan code of the BIOS.
  std::uint8_t character = 0;  ///< The character, or 0 if the key has none.
  Modifiers modifiers;
  bool extended = false;       ///< A cursor key that is not on the numeric keypad.

  /// Return true if the key types a character.
  bool is_text() const { return character >= 0x20 && character != 0x7f; }

  /// Make an event from the result of the BIOS keyboard function 10h.
  /// @param code       The register AX.
  /// @param modifiers  The keys that are down.
  static KeyPress from_bios(std::uint16_t code, Modifiers modifiers) {
    const auto scan = static_cast<std::uint8_t>(code >> 8);
    auto character = static_cast<std::uint8_t>(code);
    const bool extended = character == 0xe0 && scan != 0;
    // E0h and F0h mark the keys of the enhanced keyboard. With the scan
    // code 0 they are characters, which the user typed with the Alt key.
    if ((character == 0xe0 || character == 0xf0) && scan != 0) {
      character = 0;
    }
    return {scan, character, modifiers, extended};
  }
};

/// The scan codes that the menus and dialogs use.
namespace scan {
inline constexpr std::uint8_t kEscape = 0x01, kBackspace = 0x0e, kTab = 0x0f, kHome = 0x47, kUp = 0x48,
                              kPageUp = 0x49, kLeft = 0x4b, kRight = 0x4d, kEnd = 0x4f, kDown = 0x50,
                              kPageDown = 0x51, kDelete = 0x53, kControlTab = 0x94;
}  // namespace scan

/// A Ctrl or Alt key that the user pressed and released alone.
enum class ModifierTap : std::uint8_t { LeftControl, RightControl, Alt };

/// An event of the mouse.
struct MouseInput {
  MouseEvent::Button button = MouseEvent::Button::Left;
  MouseEvent::Action action = MouseEvent::Action::Press;
  bool shift = false;
  int row = 0;
  int column = 0;
};

using Event = std::variant<KeyPress, ModifierTap, MouseInput>;

}  // namespace openpcomm::dos
