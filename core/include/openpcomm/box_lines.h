// SPDX-License-Identifier: AGPL-3.0-only
// The shape of the characters that draw boxes.
#pragma once

#include <cstdint>

namespace openpcomm {

/// The lines that start at the center of a cell, for a character that draws
/// a box.
enum LinePart : std::uint8_t { kNoLine = 0, kLeft = 1, kRight = 2, kUp = 4, kDown = 8 };

/// Return the lines of a character, or kNoLine if it does not draw a box.
/// @param character  The Unicode number of the character.
constexpr int line_parts(char32_t character) {
  switch (character) {
    case U'\u2500': return kLeft | kRight;
    case U'\u2502': return kUp | kDown;
    case U'\u250c': return kRight | kDown;
    case U'\u2510': return kLeft | kDown;
    case U'\u2514': return kRight | kUp;
    case U'\u2518': return kLeft | kUp;
    case U'\u251c': return kUp | kDown | kRight;
    case U'\u2524': return kUp | kDown | kLeft;
    case U'\u252c': return kLeft | kRight | kDown;
    case U'\u2534': return kLeft | kRight | kUp;
    case U'\u253c': return kLeft | kRight | kUp | kDown;
    default: return kNoLine;
  }
}

}  // namespace openpcomm
