// SPDX-License-Identifier: AGPL-3.0-only
// The keyboard for Arabic and Hebrew on screens with fields.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/keyboard.h"

namespace openpcomm {

class CodePage;
class FieldScreen;
class HostSession;

/// Changes text to the codes of a screen with Arabic or Hebrew. The first code
/// is the one for the column where the line starts.
/// @param text           The text of one line, in the order in which a person
///                       reads it.
/// @param page           The code page. A character that it does not have stays.
/// @param right_to_left  The direction of the screen.
std::u32string screen_text(std::u32string_view text, const CodePage& page, bool right_to_left);

/// Types characters in the direction of their language. The host keeps the
/// characters in the order of the columns, thus a word in the other direction
/// moves with each new character. Arabic letters change their shape.
class BidiKeyboard {
 public:
  /// @param session  The session that gets the characters. It must live longer.
  explicit BidiKeyboard(HostSession& session) : session_(session) {}

  /// Type a character at the cursor.
  /// @param screen  The screen. Its code page has Arabic or Hebrew letters.
  void type(FieldScreen& screen, char32_t character);
  /// Do a key.
  /// @param screen  The screen. Its code page has Arabic or Hebrew letters.
  void key(FieldScreen& screen, Key key);
  /// Start a new text with the next character.
  void forget() { text_.reset(); }

 private:
  /// The text that the user types now. It is in one row.
  struct Text {
    std::u32string letters;   ///< The letters in the order of the keys.
    std::vector<int> places;  ///< The positions that have the text.
    Bytes codes;              ///< The host code at each position.
    std::size_t cursor = 0;   ///< The place of the cursor, from the first position.
  };

  bool is_turned(const FieldScreen& screen) const;
  bool screen_reversed() const;
  void finish(FieldScreen& screen);
  void enter_field(FieldScreen& screen);
  void type_letter(FieldScreen& screen, char32_t letter, bool right_to_left);
  bool remove_letter(FieldScreen& screen, bool right_to_left);
  void write(FieldScreen& screen, std::size_t count) const;
  bool is_at_text(const FieldScreen& screen) const;

  HostSession& session_;
  std::optional<Text> text_;
  /// The first position of the field that goes in the other direction.
  std::optional<int> reversed_field_;
};

}  // namespace openpcomm
