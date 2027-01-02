// SPDX-License-Identifier: AGPL-3.0-only
// A 5250 screen: cells, attributes, the format table and the editing of
// fields.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "openpcomm/codepage.h"
#include "openpcomm/field5250.h"
#include "openpcomm/field_screen.h"
#include "openpcomm/word_wrap.h"

namespace openpcomm {

/// One position of a 5250 screen.
struct Cell5250 {
  std::uint8_t code = 0;     ///< A character, or an attribute from X'20' to X'3F'.
  std::uint8_t primary = 0;  ///< The extended primary attribute. 0 changes nothing.
  std::uint8_t color = 0;    ///< The extended foreground color. 0 changes nothing.
  std::uint8_t glyph = 0;    ///< A value from Glyph5250. It replaces the character on the display only.
  bool underline = false;    ///< True for the selection character of a choice.
  /// Starts (X'81') or ends (X'80') two-byte characters. 0 changes nothing.
  std::uint8_t double_byte = 0;
};

/// The pictures for windows and controls. The host receives the normal
/// character of the cell.
enum class Glyph5250 : std::uint8_t {
  None, Horizontal, Vertical, UpperLeft, UpperRight, LowerLeft, LowerRight,
  RadioOff, RadioOn, CheckOff, CheckOn, ArrowUp, ArrowDown, ArrowLeft, ArrowRight, Shaft, Slider,
  ButtonLeft, ButtonRight,
};

/// The data of the Start of Header order.
struct Header5250 {
  static constexpr std::uint8_t kInputOnlyCursor = 0x10;
  static constexpr std::uint8_t kRightToLeft = 0x80;
  static constexpr std::uint8_t kReverseScreen = 0x20;

  std::uint8_t flags = 0;
  std::uint8_t first_field = 0;  ///< The first field to send. 0 is for the order of the screen.
  std::uint8_t error_row = 0;    ///< The row for errors, from 1. 0 is for the last row.
  /// The function keys that send no data. Byte 0 is for the keys 24 to 17.
  std::array<std::uint8_t, 3> command_keys{};

  /// Return true if the cursor can be only in input fields.
  bool input_only_cursor() const { return flags & kInputOnlyCursor; }
  /// Return true if the cursor moves from right to left.
  bool right_to_left() const { return flags & kRightToLeft; }
  /// Return true if the display must show the screen like a mirror image.
  bool reverse_screen() const { return flags & kReverseScreen; }
};

/// A window on the screen.
struct Window5250 {
  /// The columns of each border: an attribute, a character, an attribute.
  static constexpr int kBorder = 3;

  int row = 0, column = 0;       ///< The upper left attribute of the border, from 0. The column can be -1.
  int depth = 0, width = 0;      ///< The size of the area in the border.
  bool restrict_cursor = false;  ///< True if the cursor cannot leave the area.
  bool pull_down = false;        ///< True for a pull-down menu.

  int first_row() const { return row + 1; }
  int first_column() const { return column + kBorder; }
};

/// The formats of the data for the host.
enum class ReadFormat5250 {
  All,        ///< All fields. Each null is a blank.
  Modified,   ///< The fields with changes. Nulls in the text are blanks.
  Alternate,  ///< The fields with changes. Nulls in the text stay.
};

/// The result of a character from the user.
enum class PutResult5250 {
  Done,          ///< The cursor is at the next position.
  LastPosition,  ///< The field is full, and the cursor is at its last position.
  NoSpace,       ///< The field has no space for the character.
  WrongSet,      ///< The field does not accept one-byte or two-byte characters.
  Unknown,       ///< The host does not have the character.
};

/// A 5250 screen. The commands of the host and the keys of the user change
/// it, but it does not know the two.
class Screen5250 : public FieldScreen {
 public:
  /// The largest number of input fields.
  static constexpr std::size_t kMaxFields = 256;

  /// @param size      The size.
  /// @param codepage  The host code page. It must live longer than the screen.
  /// @param color     False for a monochrome display.
  Screen5250(ScreenSize size, const CodePage& codepage, bool color);

  /// Return true for a color display.
  bool color() const { return color_; }
  /// Return true if the screen can have two-byte characters.
  const CodePage& codepage() const override { return codepage_; }
  bool types_right_to_left() const override {
    return codepage_.right_to_left() && header_.right_to_left() && !right_to_left();
  }

  // --- The cells ---

  /// Clear all cells, all fields and all windows, and set the size.
  void clear(ScreenSize size);
  /// Return one cell.
  const Cell5250& cell(int position) const { return cells_[position]; }
  Cell5250& cell(int position) { return cells_[position]; }
  /// Write a character and keep the extended attributes.
  void put_code(int position, std::uint8_t code) override;
  /// Write a character that has a picture.
  void put_glyph(int position, std::uint8_t code, Glyph5250 glyph);
  std::uint8_t code_at(int position) const override { return cells_[position].code; }
  std::optional<std::uint8_t> shown_attribute(int position) const override;
  std::vector<ShownField> shown_fields() const override;
  /// Move rows up or down. The empty rows keep their text.
  /// @param top     The first row, from 0.
  /// @param bottom  The last row, from 0.
  /// @param count   The number of rows. A negative number moves them up.
  void roll(int top, int bottom, int count);
  /// Return the attribute that controls a position.
  std::uint8_t attribute_before(int position) const;
  /// Return the position of a row and a column.
  /// @param row     The row, from 1.
  /// @param column  The column, from 1.
  int position_of(int row, int column) const { return (row - 1) * columns() + column - 1; }

  void render(std::span<DisplayCell> cells) const override;

  /// Show a line over the screen. The cells below it stay.
  /// @param start  The first position.
  /// @param line   The cells.
  void show_line(int start, std::vector<Cell5250> line);
  /// Remove the line.
  void hide_line() {
    line_.clear();
    line_start_ = 0;  // The old position can be too large for the next screen.
  }
  /// Return the cells of the line, or an empty list.
  std::vector<Cell5250>& line() { return line_; }
  const std::vector<Cell5250>& line() const { return line_; }
  int line_start() const { return line_start_; }

  // --- The format table ---

  Header5250& header() { return header_; }
  const Header5250& header() const { return header_; }
  /// Remove all fields and set a new header.
  void clear_format(const Header5250& header = {});
  const std::vector<InputField5250>& fields() const { return fields_; }
  std::vector<InputField5250>& fields() { return fields_; }
  /// Add a field in the order of the screen.
  /// @return The index, or no value if the table is full.
  std::optional<int> add_field(InputField5250 field);
  /// Return the index of the field that has a position, or -1.
  int find_field(int position) const;
  /// Return the index of the field that starts at a position, or -1.
  int find_field_start(int start) const;
  /// Return the first part of a continued field.
  int first_segment(int index) const;
  /// Return the last part of a continued field.
  int last_segment(int index) const;
  /// Find a field from its number. A continued field has one number, and a
  /// scroll bar has none.
  /// @param number  The number, from 1.
  /// @return The index of its first part, or -1.
  int field_from_number(int number) const;
  /// Return the number of a field.
  int number_of_field(int index) const;
  /// Return true if the user or the host changed a field.
  bool any_modified() const;
  /// Set or remove the sign for a change on all parts of a field.
  void mark_field(int index, bool modified);
  /// Return true if the user can go to a field.
  bool can_enter(int index) const;

  /// Write a control that depends on the cursor again.
  /// @param index  The index of its field.
  void draw_control(int index);

  /// Make the data of the fields for the host.
  /// @param format  The format.
  /// @return No value if the order of the fields has no end.
  std::optional<Bytes> read_fields(ReadFormat5250 format) const;

  // --- Windows ---

  std::vector<Window5250>& windows() { return windows_; }
  const std::vector<Window5250>& windows() const { return windows_; }
  /// Return the window that the cursor cannot leave, or nullptr.
  const Window5250* cursor_window() const;
  /// Return true if a position holds the first attribute of the right border
  /// of the last window. The end of a field does not change this attribute.
  bool on_window_border(int position) const;
  /// Return true if the cursor can be at a position.
  bool in_cursor_area(int position) const;

  // --- The cursor ---

  /// Set the position for the Home key. No value selects the first field.
  void set_home(std::optional<int> position) { home_ = position; }
  /// Return the position for the Home key.
  int home_position() const;
  void home() override { set_cursor(home_position()); }
  void new_line() override;
  /// Move the cursor in the area of the window.
  void step_cursor(int rows, int columns);

  // --- Editing ---

  std::optional<Field> field_at(int position) const override;
  bool can_select(int position) const override;
  bool is_attribute(int) const override { return false; }
  DoubleByteUse double_byte_use() const override { return double_byte_use_of(find_field(cursor())); }
  /// Return true if a position of a field holds the sign of a number.
  bool is_sign_position(int position) const;
  /// Write a character at the cursor and move the cursor.
  /// @param code  The character.
  PutResult5250 put_character(std::uint8_t code);
  /// Write a character that can have one byte or two bytes.
  /// @param character  The character in Unicode.
  PutResult5250 put_unicode(char32_t character);
  /// Write the codes that a new field for two-byte characters needs.
  /// @param index  The field.
  void start_double_byte(int index);
  /// Remove the character at the cursor. The cursor must be in a field.
  void delete_at_cursor();
  void erase_input() override;
  /// Clear fields.
  /// @param only_modified  True to keep the fields without a change.
  void null_fields(bool only_modified);
  /// Write text to a field, as the host does. Words stay in one line.
  /// @param index  The first part of the field.
  /// @param text   The characters. The remainder of the field becomes empty.
  /// @return False if the text is too long.
  bool write_field(int index, ByteView text);
  /// Return all characters of a field and of its parts.
  Bytes field_text(int index) const;
  /// Return all positions of a field and of its parts.
  std::vector<int> field_positions(int index) const;
  /// Return the last position for a character in a field.
  int last_in_field(const Field& field) const override;
  int next_in_field(int position) const override;
  int previous_in_field(int position) const override;
  /// Find the next field for the cursor.
  std::optional<int> next_input_field(int position) const override;
  std::optional<int> previous_input_field(int position) const override;

  /// Save or restore the screen.
  /// @param archive  The archive.
  /// @param sizes    The sizes that a saved screen can have.
  void archive(Archive& archive, std::span<const ScreenSize> sizes);

 protected:
  // A 5250 display moves the cursor faster than a 3270 display.
  int fast_step() const override { return 3; }
  bool is_hidden(int position) const override;
  void copy_cell(int to, int from) override;
  void swap_cells(int first, int second) override { std::swap(cells_[first], cells_[second]); }
  void change_code(int position, std::uint8_t code) override { cells_[position].code = code; }
  void set_modified(int position, bool modified) override;
  CellRole role_at(int position) const override;

 private:
  DoubleByteUse double_byte_use_of(int index) const;
  bool write_double_byte(int index, ByteView text);
  Bytes double_byte_text(int index, ReadFormat5250 format) const;
  template <typename Type>
  PutResult5250 put(Type type);
  std::vector<LineSpan> field_lines(int index) const;
  int entry_position(int index, bool last = false) const;
  std::size_t characters_before_cursor(int index) const;
  PutResult5250 rewrap(int index, ByteView text, std::size_t cursor_in_text);
  bool word_crosses_line(int index) const;
  std::optional<std::vector<int>> read_order() const;
  void append_field(Bytes& out, int index, ReadFormat5250 format) const;
  char32_t character_of(const Cell5250& cell) const;
  std::vector<Cell5250> highlighted_cells() const;
  void render_cells(std::span<const Cell5250> in, std::span<const CellPart> parts, std::span<DisplayCell> out) const;

  const CodePage& codepage_;
  bool color_;
  std::vector<Cell5250> cells_;
  std::vector<InputField5250> fields_;
  std::vector<Window5250> windows_;
  Header5250 header_;
  bool host_reversed_ = false;  ///< True if the host selected the direction of the screen.
  std::optional<int> home_;
  std::vector<Cell5250> line_;
  int line_start_ = 0;
};

}  // namespace openpcomm
