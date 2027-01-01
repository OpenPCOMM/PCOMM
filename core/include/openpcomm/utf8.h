// SPDX-License-Identifier: AGPL-3.0-only
// Characters as UTF-8.
#pragma once

#include <string>
#include <string_view>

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

/// Remove the first character from UTF-8 text.
/// @param text  The text. It must not be empty.
/// @return The value of the first byte if the text does not start with a
///         complete character. Then the function removes only that byte.
inline char32_t take_utf8(std::string_view& text) {
  const auto byte = [&text](std::size_t at) { return static_cast<unsigned char>(text[at]); };
  const char32_t first = byte(0);
  const std::size_t length = first >= 0xf0 && first < 0xf8 ? 4 : first >= 0xe0 ? 3 : 2;
  char32_t out = first & (0xff >> (length + 1));
  bool complete = first >= 0xc2 && first < 0xf8 && text.size() >= length;
  for (std::size_t i = 1; complete && i < length; ++i) {
    complete = (byte(i) & 0xc0) == 0x80;
    out = out << 6 | (byte(i) & 0x3f);
  }
  text.remove_prefix(complete ? length : 1);
  return complete ? out : first;
}

}  // namespace openpcomm
