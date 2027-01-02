// SPDX-License-Identifier: AGPL-3.0-only
// A screen with fields. 3270 and 5250 screens inherit from it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/codepage.h"
#include "openpcomm/keyboard.h"
#include "openpcomm/screen.h"

namespace openpcomm {

/// The result of a key that changes the screen.
enum class EditResult {
  Done,
  ProtectedField,  ///< The cursor is not in an input field.
  NumericOnly,     ///< The field accepts only numbers.
  FieldFull,       ///< The field has no space for the character.
  WrongSet,        ///< The field does not accept one-byte or two-byte characters.
};

/// The part of a character that a position has.
enum class CellPart : std::uint8_t {
  Single,    ///< A one-byte character, or an attribute.
  Left,      ///< The first byte of a two-byte character.
  Right,     ///< The second byte of a two-byte character.
  ShiftOut,  ///< The control code before two-byte characters.
  ShiftIn,   ///< The control code after two-byte characters.
  Dead,      ///< A position that is too small for a two-byte character.
};

/// How the two-byte characters of a field are marked.
enum class DoubleByteUse : std::uint8_t {
  None,       ///< The field has no two-byte characters.
  Shifted,    ///< Shift Out and Shift In are around the characters.
  Existing,   ///< The same, but the user cannot add these two codes.
  Attribute,  ///< Each character has an attribute.
  Only,       ///< All characters have two bytes.
  Either,     ///< The first character selects the type for all of them.
};

/// The properties of one field.
struct Field {
  int start = 0;   ///< The first position after the attribute.
  int length = 0;  ///< The number of positions. A field can wrap at the end.
  bool is_protected = false;
  bool is_numeric = false;
};

/// A field with its attribute, as a program for the host sees it.
struct ShownField {
  Field field;
  std::uint8_t attribute = 0;  ///< The attribute in the form of the data stream.
  bool is_hidden = false;      ///< The characters do not show.
  bool is_intense = false;     ///< The characters are bright.
  bool is_modified = false;    ///< The user or the host changed the field.
  bool has_pen = false;        ///< A light pen can select the field.
};

/// How to do a key with simpler keys: first move the cursor, then press a
/// key some times.
struct KeySteps {
  std::optional<int> position;  ///< The new position of the cursor, if it moves.
  Key key = Key::Reset;
  int count = 0;  ///< How often to press the key.
};

/// The keyboard functions that are the same for all screens with fields.
/// A derived class stores the cells and gives the fields. It can also change
/// how the positions of a field follow each other.
class FieldScreen : public Screen {
 public:
  using Screen::Screen;

  /// Return the field that has a position. The position of an attribute gives
  /// the field that starts after it.
  /// @return No value if the screen has no fields.
  virtual std::optional<Field> field_at(int position) const = 0;
  /// Return true if a position holds a field attribute.
  virtual bool is_attribute(int position) const = 0;

  /// Return a field attribute with the bits of a 3270: protected X'20',
  /// numeric X'10', hidden X'0C' and modified X'01'.
  /// @param position  The position of the attribute.
  virtual std::uint8_t field_attribute(int position) const;

  /// Return the attribute that a position holds, in the form of the data
  /// stream.
  /// @return No value if the position holds a character.
  virtual std::optional<std::uint8_t> shown_attribute(int position) const = 0;
  /// Return all fields with their attributes, in the order of the screen.
  virtual std::vector<ShownField> shown_fields() const = 0;
  /// Return the host code at a position. 0 is an empty position.
  virtual std::uint8_t code_at(int position) const = 0;

  /// Return the words in the input fields that do not show their characters,
  /// for example passwords. The codes are the ones for the host.
  std::vector<Bytes> hidden_text() const;

  /// Return true if the field of the cursor does not show the characters that
  /// the user types.
  bool hides_input() const;
  /// Return true if a light pen can select the field at a position.
  virtual bool can_select(int position) const = 0;
  /// Return true if the user can type at a position.
  bool accepts(int position) const;
  /// Find the input field after the one that has a position.
  /// @return Its first position, or no value if it is not below or at the
  ///         right of the position.
  std::optional<int> field_after(int position) const;
  /// Clear the input positions in a block. Other characters in a field stay
  /// at their place.
  /// @return False if the block has no input positions.
  bool erase(const Block& block);
  /// Return the host codes of all positions.
  Bytes codes() const;
  /// Write the input positions that are different again.
  /// @param codes  The result of codes() for the same screen.
  void restore(const Bytes& codes);
  /// Write a host code at an input position, as the user does.
  void overwrite(int position, std::uint8_t code);

  /// Return the host code page.
  virtual const CodePage& codepage() const = 0;
  /// Return true if the host wants the user to type from right to left on a
  /// screen that goes from left to right.
  virtual bool types_right_to_left() const { return false; }
  /// Show the input field of the cursor like a mirror image: change the order
  /// of the cells in each row, and move the cursor. All edit functions then
  /// operate from right to left.
  /// @return False if the field cannot change.
  bool turn_field();
  /// Give the cells of turn_field() their usual order again. A program must
  /// do this before it reads the screen for the host.
  void straighten();
  /// Return the position with the same distance from the other end of its row
  /// of a field.
  /// @param field     The field.
  /// @param position  A position in the field.
  int opposite(const Field& field, int position) const;
  /// Return the input field of the cursor. A screen without fields is one
  /// large input field.
  /// @return No value if the user cannot type at the cursor.
  std::optional<Field> input_field() const;

  /// Write a character at the cursor as the user does.
  /// @param code     The host code of the character.
  /// @param numeric  True if a numeric field accepts the character.
  EditResult type(std::uint8_t code, bool numeric);
  /// Write a two-byte character at the cursor as the user does.
  /// @param code  The host code of the character.
  EditResult type_double(std::uint16_t code);
  /// Write a character at the cursor as the user does. It can have one byte
  /// or two bytes. An ASCII character becomes a wide character if the field
  /// has only these.
  /// @param character  The character.
  /// @param codepage   The host code page.
  /// @param numeric    True if a numeric field accepts the character.
  /// @return No value if the code page does not have the character.
  std::optional<EditResult> type_character(char32_t character, const CodePage& codepage, bool numeric);
  /// Return true if the screen can have two-byte characters.
  bool has_double_byte() const { return codepage().double_byte() != nullptr; }
  /// Return the part of a character that each position has.
  std::vector<CellPart> cell_parts() const;
  /// Return how the field of the cursor marks its two-byte characters.
  virtual DoubleByteUse double_byte_use() const { return DoubleByteUse::None; }
  /// Move the cursor if it is on the second byte of a character.
  /// @param forward  True to go to the next character.
  void leave_second_byte(bool forward = false);
  /// Remove the character at the cursor and move the remainder left.
  EditResult delete_character();
  /// Move the cursor left and remove the character there.
  EditResult backspace();
  /// Clear the field from the cursor to its end.
  EditResult erase_to_end_of_field();
  /// Clear all input fields and move the cursor to the first one.
  virtual void erase_input();

  /// Move the cursor to the next input field.
  void tab();
  /// Move the cursor to the start of this field or of the input field before.
  void back_tab();
  /// Move the cursor to the first input field.
  virtual void home();
  /// Move the cursor to the first input position in the rows below.
  virtual void new_line();
  /// Move the cursor by a number of rows and columns. It wraps.
  void move_cursor(int rows, int columns);

  /// Return the steps of a key that moves the cursor or erases text more
  /// than one position at a time.
  /// @return No value for all other keys.
  std::optional<KeySteps> steps_of(Key key) const;

  /// Return true if the keyboard inserts characters.
  bool insert_mode() const { return insert_mode_; }
  /// Start or stop insert mode.
  void set_insert_mode(bool insert) { insert_mode_ = insert; }

 protected:
  class DoubleByteEditor;

  /// What a position does to the two-byte characters.
  struct CellRole {
    enum class Type : std::uint8_t { Data, Attribute, ShiftOut, ShiftIn };
    Type type = Type::Data;
    /// Starts or stops an area with only two-byte characters.
    std::optional<bool> only_double;
    bool is_double = false;  ///< True if the cell has an attribute for a two-byte character.
  };

  /// Return the function of a position. Position -1 gives the state before the
  /// first position.
  virtual CellRole role_at(int position) const {
    static_cast<void>(position);
    return {};
  }
  /// Write a two-byte character.
  /// @param left   The position of the first byte.
  /// @param right  The position of the second byte.
  /// @param code   The host code.
  virtual void put_double(int left, int right, std::uint16_t code);

  /// Show a two-byte character.
  /// @param cell      The cell of the first byte.
  /// @param code      The host code.
  /// @param page      The two-byte characters of the code page.
  /// @param position  The position of the cell.
  void show_double(DisplayCell& cell, int code, const DoubleBytePage& page, int position) const;

  /// Return true if the characters of an input field do not show.
  /// @param position  A position in the field.
  virtual bool is_hidden(int position) const = 0;
  /// Write a host code and remove the special attributes of the cell.
  virtual void put_code(int position, std::uint8_t code) = 0;
  /// Move one cell with its attributes.
  /// @param to    The position that changes.
  /// @param from  The position to copy.
  virtual void copy_cell(int to, int from) = 0;
  /// Give each of two cells the content and the attributes of the other one.
  virtual void swap_cells(int first, int second) = 0;
  /// Write a host code. The attributes of the cell stay.
  virtual void change_code(int position, std::uint8_t code) = 0;
  /// Set or remove the sign that the user changed a field.
  /// @param position  A position in the field.
  /// @param modified  The new value.
  virtual void set_modified(int position, bool modified) = 0;

  /// Return the position after another one in the same field.
  virtual int next_in_field(int position) const { return next(position); }
  /// Return the position before another one in the same field.
  virtual int previous_in_field(int position) const { return previous(position); }
  /// Return the last position of an input field.
  virtual int last_in_field(const Field& field) const { return wrap(field.start + field.length - 1); }

  /// Return the number of positions that the fast cursor keys move.
  virtual int fast_step() const { return 2; }

  /// Return the last position that insert and delete can change. This is the
  /// end of the field, or the end of the row on a screen without fields.
  int last_position() const;
  /// Return the positions of a field from one position to a later one, with
  /// the two ends. The parts of a 5250 field can overlap other fields. Then
  /// there can be no path, and the result has only the first position.
  /// @param from  The first position.
  /// @param to    The last position.
  std::vector<int> path_in_field(int from, int to) const;
  /// Move characters one position right to make a space at the first position.
  /// @param path   The positions.
  /// @param count  The number of positions that change. The character at the
  ///               last one is lost.
  void shift_right(const std::vector<int>& path, std::size_t count);

  /// Find the next input position after an attribute.
  /// @param position  The position to start from.
  /// @return The first position of the next input field, or no value.
  virtual std::optional<int> next_input_field(int position) const;
  /// Find the last input field that starts before a position.
  /// @param position  The position to start from.
  /// @return The first position of the input field, or no value.
  virtual std::optional<int> previous_input_field(int position) const;
  /// Move the cursor over attributes after a character was typed.
  void skip_attributes();

 private:
  void finish_edit(int position);
  bool is_blank(int position) const;
  void mirror_cells(const Field& field);
  int word_start(int direction) const;
  int end_of_text(const Field& field) const;
  int word_length() const;

  bool insert_mode_ = false;
  std::optional<Field> turned_;  ///< The field that is a mirror image.
};

}  // namespace openpcomm
