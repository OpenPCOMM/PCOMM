// SPDX-License-Identifier: AGPL-3.0-only
// A screen with fields. 3270 and 5250 screens inherit from it.
#pragma once

#include <cstdint>
#include <optional>

#include "openpcomm/screen.h"

namespace openpcomm {

/// The result of a key that changes the screen.
enum class EditResult {
  Done,
  ProtectedField,  ///< The cursor is not in an input field.
  NumericOnly,     ///< The field accepts only numbers.
  FieldFull,       ///< Insert mode has no space for the character.
};

/// The properties of one field.
struct Field {
  int start = 0;   ///< The first position after the attribute.
  int length = 0;  ///< The number of positions. A field can wrap at the end.
  bool is_protected = false;
  bool is_numeric = false;
};

/// The keyboard functions that are the same for all screens with fields.
/// A derived class stores the cells and gives the fields.
class FieldScreen : public Screen {
 public:
  using Screen::Screen;

  /// Return the field that has a position. The position of an attribute gives
  /// the field that starts after it.
  /// @return No value if the screen has no fields.
  virtual std::optional<Field> field_at(int position) const = 0;
  /// Return true if a position holds a field attribute.
  virtual bool is_attribute(int position) const = 0;

  /// Write a character at the cursor as the user does.
  /// @param code     The host code of the character.
  /// @param numeric  True if a numeric field accepts the character.
  EditResult type(std::uint8_t code, bool numeric);
  /// Remove the character at the cursor and move the remainder left.
  EditResult delete_character();
  /// Move the cursor left and remove the character there.
  EditResult backspace();
  /// Clear the field from the cursor to its end.
  EditResult erase_to_end_of_field();
  /// Clear all input fields and move the cursor to the first one.
  void erase_input();

  /// Move the cursor to the next input field.
  void tab();
  /// Move the cursor to the start of this field or of the input field before.
  void back_tab();
  /// Move the cursor to the first input field.
  void home();
  /// Move the cursor to the first input position in the rows below.
  void new_line();
  /// Move the cursor by a number of rows and columns. It wraps.
  void move_cursor(int rows, int columns);

  /// Return true if the keyboard inserts characters.
  bool insert_mode() const { return insert_mode_; }
  /// Start or stop insert mode.
  void set_insert_mode(bool insert) { insert_mode_ = insert; }

 protected:
  /// Return the host code at a position. 0 is an empty position.
  virtual std::uint8_t code_at(int position) const = 0;
  /// Write a host code and remove the special attributes of the cell.
  virtual void put_code(int position, std::uint8_t code) = 0;
  /// Move one cell with its attributes.
  /// @param to    The position that changes.
  /// @param from  The position to copy.
  virtual void copy_cell(int to, int from) = 0;
  /// Set or remove the sign that the user changed a field.
  /// @param position  A position in the field.
  /// @param modified  The new value.
  virtual void set_modified(int position, bool modified) = 0;

  /// Find the next input position after an attribute.
  /// @param position  The position to start from.
  /// @return The first position of the next input field, or no value.
  std::optional<int> next_input_field(int position) const;
  /// Move the cursor over attributes after a character was typed.
  void skip_attributes();

 private:
  std::optional<Field> input_field() const;
  int last_position() const;

  bool insert_mode_ = false;
};

}  // namespace openpcomm
