// SPDX-License-Identifier: AGPL-3.0-only
// Characters as UTF-8.
#pragma once

#include <string>

namespace openpcomm {

/// Add a character to UTF-8 text.
/// @param out        The text.
/// @param character  The Unicode number of the character.
inline void append_utf8(std::string& out, char32_t character) {
  const auto put = [&out](char32_t byte) { out.push_back(static_cast<char>(byte)); };
  if (character < 0x80) {
    put(character);
    return;
  }
  if (character < 0x800) {
    put(0xc0 | character >> 6);
  } else {
    if (character < 0x10000) {
      put(0xe0 | character >> 12);
    } else {
      put(0xf0 | character >> 18);
      put(0x80 | (character >> 12 & 0x3f));
    }
    put(0x80 | (character >> 6 & 0x3f));
  }
  put(0x80 | (character & 0x3f));
}

}  // namespace openpcomm
