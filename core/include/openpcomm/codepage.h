// SPDX-License-Identifier: AGPL-3.0-only
// Single-byte EBCDIC code pages.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "openpcomm/bytes.h"

namespace openpcomm {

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

  /// Change one EBCDIC byte to Unicode.
  /// @return The character, or 0 if the byte has no character.
  char32_t to_unicode(std::uint8_t byte) const { return unicode_[byte]; }
  /// Change one Unicode character to EBCDIC.
  /// @return The byte, or no value if the code page does not have the character.
  std::optional<std::uint8_t> from_unicode(char32_t character) const;
  /// Change ASCII text to EBCDIC. A character that is not in the code page
  /// becomes a SUB character (X'3F').
  Bytes encode(const std::string& text) const;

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
  std::unordered_map<char32_t, std::uint8_t> ebcdic_;
};

/// Change one byte of the APL and line-drawing set to Unicode.
/// @return The character, or 0 if the byte has no character.
char32_t apl_to_unicode(std::uint8_t byte);

}  // namespace openpcomm
