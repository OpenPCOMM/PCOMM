// SPDX-License-Identifier: AGPL-3.0-only
// The 3270 character buffer and the commands that change it.
#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/codepage.h"
#include "openpcomm/field_screen.h"
#include "openpcomm/graphics3270.h"
#include "openpcomm/symbol_sets.h"
#include "openpcomm/tn3270e.h"

namespace openpcomm {

/// The attribute byte of a 3270 field.
struct FieldAttribute {
  static constexpr std::uint8_t kProtected = 0x20, kNumeric = 0x10, kDisplayMask = 0x0c, kDetectable = 0x04,
                                kIntense = 0x08, kHidden = 0x0c, kModified = 0x01;
  std::uint8_t bits = 0;

  bool is_protected() const { return (bits & kProtected) != 0; }
  bool is_numeric() const { return (bits & kNumeric) != 0; }
  bool is_hidden() const { return (bits & kDisplayMask) == kHidden; }
  bool is_intense() const { return (bits & kDisplayMask) == kIntense; }
  /// Return true if the light pen can select the field.
  bool is_detectable() const {
    const int display = bits & kDisplayMask;
    return display == kDetectable || display == kIntense;
  }
  bool is_modified() const { return (bits & kModified) != 0; }
};

/// The extended attributes of a field or of a character. The value 0 is the
/// default.
struct ExtendedAttributes {
  std::uint8_t highlight = 0;
  std::uint8_t foreground = 0;
  std::uint8_t background = 0;
  std::uint8_t charset = 0;
  std::uint8_t transparency = 0;
  std::uint8_t input_control = 0;

  bool operator==(const ExtendedAttributes&) const = default;

  /// Return the attribute for a 3270 type code, or nullptr if there is none.
  std::uint8_t* find(std::uint8_t type);
};

/// How much information a read command returns.
enum class ReplyMode : std::uint8_t { Field = 0, ExtendedField = 1, Character = 2 };

/// The events of the Write command that are not on the screen.
struct WriteActions {
  bool restore_keyboard = false;
  bool sound_alarm = false;
  bool start_printer = false;
};

/// One 3270 presentation space.
class Screen3270 : public FieldScreen {
 public:
  /// @param rows      The number of rows.
  /// @param columns   The number of columns.
  /// @param codepage  The host code page. It must live longer than the screen.
  Screen3270(int rows, int columns, const CodePage& codepage);

  const CodePage& codepage() const override { return codepage_; }

  /// Clear the screen and change its size. The reply mode does not change.
  void erase(int rows, int columns);
  /// Do the orders and the data of a Write command.
  /// @param data     The data, from the Write Control Character.
  /// @param erased   True if the command also cleared the screen.
  /// @param actions  The output for the keyboard, the alarm and the printer.
  CommandResult write(ByteView data, bool erased, WriteActions& actions);
  /// Clear all input fields and remove their Modified sign.
  void erase_all_unprotected();

  /// Make the reply to Read Modified, without the AID.
  /// @param send_data  False to send only the field addresses.
  Bytes read_modified(bool send_data = true) const;
  /// Make the reply to Read Buffer, without the AID.
  Bytes read_buffer() const;
  /// Return the cursor position as a 3270 address.
  Bytes cursor_address() const;

  /// Set the reply mode.
  /// @param mode   The mode.
  /// @param types  The attribute types to send in the Character mode.
  void set_reply_mode(ReplyMode mode, Bytes types = {});
  /// Return the reply mode.
  ReplyMode reply_mode() const { return reply_mode_; }
  /// Show the symbols and the graphics of the host.
  /// @param symbols  The symbols, or nullptr. They must live longer than the
  ///                 screen.
  void use_symbols(const SymbolSets* symbols) { symbols_ = symbols; }
  /// Return the graphics behind the characters. use_symbols() must come
  /// first.
  Graphics3270& graphics();
  /// Remove the graphics.
  void erase_graphics() { graphics_.reset(); }

  /// Use 16-bit addresses, as Create Partition can ask.
  void set_wide_addresses(bool wide) { wide_addresses_ = wide; }

  /// Select the field at a position with the light pen.
  /// @return The AID to send (Enter or Selector Pen), or 0 if there is none.
  ///         No value if the position is not in a field for the pen.
  std::optional<std::uint8_t> select(int position);

  /// Write codes over the characters of a field, also if it is protected.
  /// The field then has the Modified sign.
  /// @param position  The position of the first code.
  /// @param codes     The host codes. They must end before the next attribute.
  void put_codes(int position, ByteView codes);
  /// Do not show the characters of a field.
  /// @param position  The position of the attribute.
  void hide_field(int position);

  /// Write text from the SNA control point at the cursor. NL starts a row.
  /// After the last row, the screen moves up.
  void write_text(ByteView text);
  /// Return the characters from a position to the cursor, without the empty ones.
  Bytes text_from(int position) const;

  /// Return the attribute of the field at a position, or no value on a
  /// screen without fields.
  std::optional<FieldAttribute> attribute_at(int position) const;
  /// Return the host code at a position, for tests and traces.
  std::uint8_t code(int position) const { return cells_[position].code; }
  std::uint8_t code_at(int position) const override { return cells_[position].code; }
  std::optional<std::uint8_t> shown_attribute(int position) const override;
  std::vector<ShownField> shown_fields() const override;

  std::optional<Field> field_at(int position) const override;
  std::uint8_t field_attribute(int position) const override { return cells_[position].field.bits & 0x3f; }
  bool can_select(int position) const override;
  bool is_attribute(int position) const override { return cells_[position].is_attribute; }
  void render(std::span<DisplayCell> cells) const override;
  CellPicture picture(int position) const override;
  DoubleByteUse double_byte_use() const override;

  /// The 3270 form of an address. Small screens use 12 bits.
  /// @param position  The position.
  /// @param size      The number of positions of the screen.
  /// @param wide      True for 16-bit addresses.
  static Bytes encode_address(int position, int size, bool wide = false);

 protected:
  bool is_hidden(int position) const override;
  void put_code(int position, std::uint8_t code) override;
  void copy_cell(int to, int from) override { cells_[to] = cells_[from]; }
  void swap_cells(int first, int second) override { std::swap(cells_[first], cells_[second]); }
  void change_code(int position, std::uint8_t code) override { cells_[position].code = code; }
  void set_modified(int position, bool modified) override;
  CellRole role_at(int position) const override;
  void put_double(int left, int right, std::uint16_t code) override;

 private:
  /// One position. An attribute uses a position on the screen.
  struct Cell {
    std::uint8_t code = 0;
    bool graphic_escape = false;
    bool is_attribute = false;
    FieldAttribute field;
    ExtendedAttributes extended;
  };
  class Writer;

  std::optional<int> find_attribute(int position) const;
  void move_text_cursor();
  void append_address(Bytes& out, int position) const;
  bool starts_pair(int position, std::uint8_t charset) const;
  void append_cell(Bytes& out, const Cell& cell, ExtendedAttributes& last) const;
  DisplayCell display(int position, const Cell* field, CellPart part) const;
  ExtendedAttributes attributes_of(const Cell& cell, const Cell* field) const;
  const SymbolSets::Store* symbols_of(const ExtendedAttributes& attributes) const;

  const CodePage& codepage_;
  const SymbolSets* symbols_ = nullptr;
  std::optional<Graphics3270> graphics_;
  std::vector<Cell> cells_;
  int attribute_count_ = 0;
  ReplyMode reply_mode_ = ReplyMode::Field;
  Bytes reply_types_;
  bool wide_addresses_ = false;
};

}  // namespace openpcomm
