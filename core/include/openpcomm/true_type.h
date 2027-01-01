// SPDX-License-Identifier: AGPL-3.0-only
// Reads a TrueType font and makes a smaller font with only some characters.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// A TrueType font for a PDF file.
class TrueTypeFont {
 public:
  /// Read a font.
  /// @param data  The content of the font file. From a collection of fonts,
  ///              the program uses the first font.
  /// @return No value if the font is not correct, or if its license does not
  ///         permit a copy in a document.
  static std::optional<TrueTypeFont> read(Bytes data);
  // A copy would refer to the data of the first object.
  TrueTypeFont(const TrueTypeFont&) = delete;
  TrueTypeFont& operator=(const TrueTypeFont&) = delete;
  TrueTypeFont(TrueTypeFont&&) = default;
  TrueTypeFont& operator=(TrueTypeFont&&) = default;

  /// Return the glyph of a character, or 0 if the font does not have it.
  int glyph(char32_t character) const;
  /// Return the width of a glyph, in 1/1000 of the font size.
  int width(int glyph) const;
  /// Return the height above the line of the characters, in 1/1000.
  int ascent() const { return scaled(signed16(hhea_.data(), 4)); }
  /// Return the depth below the line of the characters, in 1/1000. It is
  /// negative.
  int descent() const { return scaled(signed16(hhea_.data(), 6)); }
  /// Return the box around all glyphs: left, bottom, right and top.
  std::array<int, 4> box() const;

  /// Return a font file that has the shape of only some glyphs. The glyphs
  /// keep their numbers.
  /// @param glyphs  The numbers of the glyphs.
  Bytes subset(std::set<int> glyphs) const;

 private:
  explicit TrueTypeFont(Bytes data) : data_(std::move(data)) {}

  /// Read a signed 16-bit number.
  static int signed16(const std::uint8_t* data, std::size_t at) {
    return static_cast<std::int16_t>(data[at] << 8 | data[at + 1]);
  }
  ByteView table(std::string_view name) const;
  ByteView outline(int glyph) const;
  int scaled(int value) const { return value * 1000 / units_; }
  bool find_characters();

  Bytes data_;
  std::size_t directory_ = 0;  ///< The place of the list of the tables.
  // The views below are parts of data_. A move of the vector keeps them.
  ByteView head_, hhea_, hmtx_, loca_, glyf_;
  ByteView map_;       ///< The table of the characters.
  int units_ = 1000;   ///< The units of the font size.
  int glyphs_ = 0;     ///< The number of glyphs.
  int widths_ = 0;     ///< The number of widths in hmtx.
  bool long_ = false;  ///< The places of the glyphs have 32 bits.
};

}  // namespace openpcomm
