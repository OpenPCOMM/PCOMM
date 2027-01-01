// SPDX-License-Identifier: AGPL-3.0-only
// EBCDIC code pages.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

namespace tables {
struct DoubleByteData;
}

/// The control codes that start and end two-byte characters.
inline constexpr std::uint8_t kShiftOut = 0x0e, kShiftIn = 0x0f;

/// The characters with two bytes of a code page for Japanese, Korean or
/// Chinese.
class DoubleBytePage {
 public:
  /// @param data  The table. It must live longer than this object.
  explicit DoubleBytePage(const tables::DoubleByteData& data) : data_(data) {}

  /// Return the character set ID and code page ID for the Query Reply.
  std::uint32_t charset_id() const;
  /// Change a code to Unicode.
  /// @return The character, or 0 if the code has no character.
  char32_t to_unicode(std::uint16_t code) const;
  /// Change a character to its code.
  /// @return No value if the code page does not have the character.
  std::optional<std::uint16_t> from_unicode(char32_t character) const;

 private:
  const std::vector<std::uint16_t>& codes() const;

  const tables::DoubleByteData& data_;
  /// The code for each Unicode character. The first use makes the list.
  mutable std::vector<std::uint16_t> codes_;
};

/// Return the form of an ASCII character that is as wide as two characters.
/// @return 0 if there is no such form.
constexpr char32_t full_width(char32_t character) {
  return character == U' ' ? U'\u3000' : character > U' ' && character < 0x7f ? character + 0xfee0 : 0;
}

/// Changes characters between EBCDIC and Unicode for one host code page.
class CodePage {
 public:
  /// Find a code page.
  /// @param number  The number, for example 37 or 1140.
  /// @return The code page, or nullptr if the program does not have it.
  static const CodePage* find(int number);
  /// Return the numbers of all code pages, from low to high.
  static std::vector<int> numbers();

  /// Return the number of this code page.
  int number() const { return number_; }
  /// Return the character set ID and code page ID for the Query Reply.
  std::uint32_t charset_id() const { return charset_id_; }

  /// Return true if the code page has Arabic or Hebrew letters.
  bool right_to_left() const { return right_to_left_; }

  /// Change one EBCDIC byte to Unicode.
  /// @return The character, or 0 if the byte has no character.
  char32_t to_unicode(std::uint8_t byte) const { return unicode_[byte]; }
  /// Change one Unicode character to EBCDIC.
  /// @return The byte, or no value if the code page does not have the character.
  std::optional<std::uint8_t> from_unicode(char32_t character) const;
  /// Change one Unicode character to EBCDIC. If the code page does not have
  /// the shape of an Arabic letter, the result is a similar shape.
  /// @return The byte, or no value if the code page does not have the letter.
  std::optional<std::uint8_t> from_shape(char32_t character) const;
  /// Change ASCII text to EBCDIC. A character that is not in the code page
  /// becomes a SUB character (X'3F').
  Bytes encode(const std::string& text) const;
  /// Change text to EBCDIC. Shift Out and Shift In are around the two-byte
  /// characters. A character that is not in the code page becomes a SUB
  /// character (X'3F').
  Bytes encode(std::u32string_view text) const;
  /// Change EBCDIC to text. Shift Out and Shift In select the characters, and
  /// they are not in the output. A byte without a character becomes a space.
  std::u32string decode(ByteView data) const;
  /// Return the two-byte characters, or nullptr if the code page has none.
  const DoubleBytePage* double_byte() const { return double_byte_.get(); }

 private:
  /// Make a code page from a table.
  /// @param number      The number of the code page.
  /// @param charset_id  The IDs for the Query Reply.
  /// @param unicode     The table with 256 characters.
  CodePage(int number, std::uint32_t charset_id, const std::uint16_t* unicode);
  static const std::vector<CodePage>& all();

  int number_;
  std::uint32_t charset_id_;
  const std::uint16_t* unicode_;
  bool right_to_left_ = false;
  std::unordered_map<char32_t, std::uint8_t> ebcdic_;
  std::unique_ptr<DoubleBytePage> double_byte_;
};

/// Change one byte of the APL and line-drawing set to Unicode.
/// @return The character, or 0 if the byte has no character.
char32_t apl_to_unicode(std::uint8_t byte);

}  // namespace openpcomm
