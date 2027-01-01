// SPDX-License-Identifier: AGPL-3.0-only
// Changes a field that can have two-byte characters. The rules are in
// chapter 12 of the 3270 Data Stream Programmer's Reference, GA23-0059.
#pragma once

#include <vector>

#include "openpcomm/field_screen.h"

namespace openpcomm {

/// Does one edit in the field of the cursor. A place is an index in the field.
/// All characters stay complete, and each Shift Out keeps its Shift In.
class FieldScreen::DoubleByteEditor {
 public:
  /// @param screen  The screen to change.
  /// @param field   The field of the cursor.
  DoubleByteEditor(FieldScreen& screen, const Field& field);

  /// Write a one-byte character at the cursor.
  EditResult type(std::uint8_t code);
  /// Write a two-byte character at the cursor.
  EditResult type_double(std::uint16_t code);
  /// Remove the character at the cursor.
  void erase();
  /// Remove the character before the cursor.
  void backspace();
  /// Clear the field from the cursor to its end.
  void erase_to_end();
  /// Return the number of characters from the cursor to the next word.
  int word_length() const;

 private:
  int size() const { return static_cast<int>(positions_.size()); }
  CellPart part(int place) const { return place < 0 || place >= size() ? CellPart::Dead : parts_[place]; }
  bool is_pair(int place) const { return part(place) == CellPart::Left; }
  std::uint8_t code(int place) const { return screen_.code_at(positions_[place]); }
  bool is_empty_pair(int place) const { return code(place) == 0 && code(place + 1) == 0; }
  void copy_pair(int to, int from);
  bool has_only_pairs() const;
  std::vector<int> pairs_from(int place) const;
  void refresh();
  void put(int place, std::uint8_t code) { screen_.put_code(positions_[place], code); }
  void put_pair(int place, std::uint16_t code) { screen_.put_double(positions_[place], positions_[place + 1], code); }
  bool make_space(int place, int count);
  void remove(int place, int count);
  EditResult type_pair_only(std::uint16_t code);
  void continue_single(int place);
  void continue_double(int place);
  EditResult finish(int place);

  FieldScreen& screen_;
  std::vector<int> positions_;
  std::vector<CellPart> parts_;
  int cursor_ = 0;
  DoubleByteUse use_;
};

}  // namespace openpcomm
