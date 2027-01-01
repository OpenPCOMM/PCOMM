// SPDX-License-Identifier: AGPL-3.0-only
// The order and the shapes of Arabic and Hebrew text.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace openpcomm {

/// The direction that a character gives to a text.
enum class TextDirection : std::uint8_t {
  Left,     ///< From left to right, for example Latin letters.
  Right,    ///< From right to left: Hebrew and Arabic letters.
  Number,   ///< A digit. Numbers go from left to right in each text.
  Neutral,  ///< The characters around it give the direction.
};

/// Return the direction of a character.
TextDirection direction_of(char32_t character);
/// Return true for an Arabic letter, also in one of its shapes.
bool is_arabic(char32_t character);
/// Return the character that looks like a mirror image, for example ) for (.
/// Other characters do not change.
char32_t mirrored(char32_t character);

/// Return the place in the text of each screen column. Column 0 is at the left,
/// or at the right if the text goes from right to left.
/// @param text           The text in the order in which a person reads it.
/// @param right_to_left  The direction of the text and of the screen.
std::vector<int> screen_order(std::u32string_view text, bool right_to_left);
/// Change text from the order in which a person reads it to the order of the
/// columns. The same function also does the opposite change.
/// @param text           The text of one line.
/// @param right_to_left  The direction of the text and of the screen.
std::u32string change_order(std::u32string_view text, bool right_to_left);

/// Give each Arabic letter the shape that agrees with the letters near it.
/// @param text   The text in the order in which a person reads it.
/// @param joins  The number of characters at the start that can become one
///               character: Lam and Alef.
std::u32string shape_arabic(std::u32string_view text, std::size_t joins = std::u32string_view::npos);
/// Return the shape of a letter on the screen. A code page has one code for the
/// isolated and the final shape of most letters, and one for the initial and
/// the medial shape.
/// @param letter  The letter, with or without a shape.
/// @param right   The character at its right, in its shape.
char32_t shown_shape(char32_t letter, char32_t right);
/// Change the shapes of Arabic letters back to the usual letters.
std::u32string remove_shapes(std::u32string_view text);
/// Return the shapes that can replace a shape in a code page that does not
/// have it. The best one is the first, and it is the shape itself.
std::u32string similar_shapes(char32_t shape);

}  // namespace openpcomm
