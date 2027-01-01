// SPDX-License-Identifier: AGPL-3.0-only
// The default functions of the PC keys.
#pragma once

#include <afxwin.h>

#include <optional>

#include "openpcomm/keyboard.h"

namespace openpcomm {

/// The Shift, Ctrl and Alt keys that are down.
struct Modifiers {
  bool shift = false;
  bool control = false;
  bool alt = false;
  bool operator==(const Modifiers&) const = default;

  /// Return the keys that are down now.
  static Modifiers now();
};

/// The code for the Enter key of the numeric keypad. Windows gives it the
/// same code as the other Enter key.
inline constexpr UINT kKeypadReturn = 0x100 + VK_RETURN;

/// Return the function of a PC key.
/// @param virtual_key  The code of Windows, for example VK_F1, or kKeypadReturn.
/// @param modifiers    The keys that are down at the same time.
/// @param keyboard     The type of keyboard that the session needs.
/// @return No value if the key has no function.
std::optional<Key> find_key(UINT virtual_key, Modifiers modifiers, KeyboardType keyboard);

/// Return the function of a Ctrl key that the user presses alone.
/// @param right     True for the right Ctrl key.
/// @param keyboard  The type of keyboard that the session needs.
/// @return No value if the key has no function.
std::optional<Key> control_key(bool right, KeyboardType keyboard);

}  // namespace openpcomm
