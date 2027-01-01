// SPDX-License-Identifier: AGPL-3.0-only
// The functions of the PC keys in DOS.
#pragma once

#include <optional>
#include <span>
#include <string>

#include "event.h"

namespace openpcomm::dos {

/// A function that the Keys menu shows.
struct KeyName {
  Key key;
  const char* label;
};

/// Return the function of a key.
/// @param press     The key.
/// @param keyboard  The type of keyboard that the session needs.
/// @return No value if the key has no function.
std::optional<Key> find_key(const KeyPress& press, KeyboardType keyboard);
/// Return the function of a Ctrl key that the user presses alone.
/// @param right  True for the right Ctrl key.
Key control_key(bool right, KeyboardType keyboard);
/// Return the functions for the Keys menu.
std::span<const KeyName> key_names(KeyboardType keyboard);
/// Return the name of the PC key for a function, or an empty text.
std::string shortcut(Key key, KeyboardType keyboard);

}  // namespace openpcomm::dos
