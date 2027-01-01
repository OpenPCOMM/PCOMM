// SPDX-License-Identifier: AGPL-3.0-only
// The functions of the PC keys in DOS.
#pragma once

#include <span>
#include <string>

#include "event.h"
#include "openpcomm/keyboard_map.h"

namespace openpcomm::dos {

/// A function that the Keys menu shows.
struct KeyName {
  Key key;
  const char* label;
};

/// Return the number of a key of the BIOS, for the keyboard map.
/// @return The position 0 if the map cannot have the key.
KeyChord chord_of(const KeyPress& press);
/// Return the number of a Ctrl key that the user presses alone.
/// @param right  True for the right Ctrl key.
KeyChord chord_of(bool right);
/// Give Clear to keys that DOS has. The BIOS has no code for the Pause key.
/// @param map  The layout or the file of the user.
void add_dos_keys(KeyboardMap& map);
/// Return the functions for the Keys menu.
std::span<const KeyName> key_names(KeyboardType keyboard);
/// Return the name of the PC key for a function, or an empty text.
std::string shortcut(Key key, const KeyboardMap& map);

}  // namespace openpcomm::dos
