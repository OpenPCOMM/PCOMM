// SPDX-License-Identifier: AGPL-3.0-only
// The behavior follows the 3270 Data Stream Programmer's Reference
// (GA23-0059). The manual does not give all details of the Program Tab
// order. For these, this file does the same as x3270.
#include "openpcomm/screen3270.h"

#include <algorithm>
#include <utility>

#include "ds3270.h"

namespace openpcomm {

using namespace ds3270;

namespace {

// Screens with more positions than this use 14-bit addresses.
constexpr int kMax12BitSize = 4096;

/// Return true for a code that the terminal stores as a control code.
bool is_format_control(std::uint8_t code) {
  switch (code) {
    case kNull:
    case kFormFeed:
    case kCarriageReturn:
    case kNewLine:
    case kEndOfMedium:
    case kDuplicate:
    case kFieldMark:
    case kSubstitute:
    case kEightOnes: return true;
    default: return false;
  }
}

/// Change a color code of the host (X'F1' to X'FF') to a Color.
/// @param code      The code. 0 is the default.
/// @param fallback  The color for the default.
Color color_of(std::uint8_t code, Color fallback) {
  return code >= 0xf0 ? static_cast<Color>(code - 0xf0) : fallback;
}

}  // namespace

std::uint8_t* ExtendedAttributes::find(std::uint8_t type) {
  switch (type) {
    case kHighlight: return &highlight;
    case kForeground: return &foreground;
    case kBackground: return &background;
    case kCharacterSet: return &charset;
    case kTransparency: return &transparency;
    case kInputControl: return &input_control;
    default: return nullptr;
  }
}

Screen3270::Screen3270(int rows, int columns, const CodePage& codepage)
    : FieldScreen(rows, columns), codepage_(codepage), cells_(size()) {}

void Screen3270::erase(int rows, int columns) {
  if (ScreenSize{rows, columns} != screen_size()) {
    graphics_.reset();
  }
  set_size(rows, columns);
  cells_.assign(size(), Cell{});
  attribute_count_ = 0;
}

std::optional<int> Screen3270::find_attribute(int position) const {
  if (attribute_count_ == 0) {
    return std::nullopt;
  }
  while (!cells_[position].is_attribute) {
    position = previous(position);
  }
  return position;
}

std::optional<FieldAttribute> Screen3270::attribute_at(int position) const {
  const auto found = find_attribute(position);
  return found ? std::optional(cells_[*found].field) : std::nullopt;
}

std::optional<std::uint8_t> Screen3270::shown_attribute(int position) const {
  constexpr std::uint8_t kCharacter = 0xc0;  // These bits make a character of the code.
  if (!is_attribute(position)) {
    return std::nullopt;
  }
  return static_cast<std::uint8_t>(field_attribute(position) | kCharacter);
}

std::vector<ShownField> Screen3270::shown_fields() const {
  std::vector<ShownField> out;
  for (int position = 0; position < size(); ++position) {
    if (!is_attribute(position)) {
      continue;
    }
    const FieldAttribute bits{field_attribute(position)};
    const int start = next(position);
    // If the next position is also an attribute, its field is a different one.
    const auto found = is_attribute(start) ? std::nullopt : field_at(start);
    out.push_back({.field = {start, found ? found->length : 0, bits.is_protected(), bits.is_numeric()},
                   .attribute = *shown_attribute(position),
                   .is_hidden = bits.is_hidden(),
                   .is_intense = bits.is_intense(),
                   .is_modified = bits.is_modified(),
                   .has_pen = bits.is_detectable()});
  }
  return out;
}

bool Screen3270::is_hidden(int position) const {
  const auto attribute = attribute_at(position);
  return attribute && attribute->is_hidden();
}

std::optional<Field> Screen3270::field_at(int position) const {
  const auto attribute = find_attribute(position);
  if (!attribute) {
    return std::nullopt;
  }
  Field field;
  field.start = next(*attribute);
  field.is_protected = cells_[*attribute].field.is_protected();
  field.is_numeric = cells_[*attribute].field.is_numeric();
  // The part before the position is in the field already.
  int end = position == *attribute ? field.start : position;
  field.length = wrap(end - field.start);
  while (!cells_[end].is_attribute) {
    ++field.length;
    end = next(end);
  }
  return field;
}

void Screen3270::put_code(int position, std::uint8_t code) {
  // Text from the control point can replace a field attribute.
  attribute_count_ -= static_cast<int>(cells_[position].is_attribute);
  cells_[position] = Cell{};
  cells_[position].code = code;
}

void Screen3270::put_codes(int position, ByteView codes) {
  set_modified(position, true);
  for (const std::uint8_t code : codes) {
    // An attribute that the host did not expect here stays.
    if (position < size() && !cells_[position].is_attribute) {
      put_code(position, code);
    }
    ++position;
  }
}

void Screen3270::hide_field(int position) {
  if (cells_[position].is_attribute) {
    cells_[position].field.bits |= FieldAttribute::kHidden;
  }
}

void Screen3270::set_modified(int position, bool modified) {
  if (const auto attribute = find_attribute(position)) {
    std::uint8_t& bits = cells_[*attribute].field.bits;
    bits = static_cast<std::uint8_t>(modified ? bits | FieldAttribute::kModified
                                              : bits & ~FieldAttribute::kModified);
  }
}

void Screen3270::set_reply_mode(ReplyMode mode, Bytes types) {
  reply_mode_ = mode;
  reply_types_ = std::move(types);
}

void Screen3270::erase_all_unprotected() { erase_input(); }

// ---------------------------------------------------------------------------
// Two-byte characters

FieldScreen::CellRole Screen3270::role_at(int position) const {
  const auto start = position < 0 ? find_attribute(size() - 1) : std::optional(position);
  if (!start) {
    return {};
  }
  const Cell& cell = cells_[*start];
  if (cell.is_attribute) {
    return {CellRole::Type::Attribute, cell.extended.charset == kDoubleByteSet, false};
  }
  if (cell.extended.charset == kDoubleByteSet) {
    return {CellRole::Type::Data, {}, true};
  }
  return {cell.graphic_escape          ? CellRole::Type::Data
          : cell.code == kShiftOut ? CellRole::Type::ShiftOut
          : cell.code == kShiftIn  ? CellRole::Type::ShiftIn
                                   : CellRole::Type::Data,
          {}, false};
}

DoubleByteUse Screen3270::double_byte_use() const {
  const auto attribute = find_attribute(cursor());
  const ExtendedAttributes field = attribute ? cells_[*attribute].extended : ExtendedAttributes{};
  if (field.charset == kDoubleByteSet) {
    return DoubleByteUse::Only;
  }
  // The host permits Shift Out and Shift In for each field.
  return (field.input_control & 1) != 0             ? DoubleByteUse::Shifted
         : reply_mode_ == ReplyMode::Character ? DoubleByteUse::Attribute
                                               : DoubleByteUse::Existing;
}

void Screen3270::put_double(int left, int right, std::uint16_t code) {
  // An attribute is necessary if there is no Shift Out before the character.
  const bool needs_attribute =
      cells_[left].extended.charset == kDoubleByteSet ||
      (double_byte_use() == DoubleByteUse::Attribute && cell_parts()[left] == CellPart::Single);
  FieldScreen::put_double(left, right, code);
  if (needs_attribute) {
    cells_[left].extended.charset = cells_[right].extended.charset = kDoubleByteSet;
  }
}

/// Return true if the next byte for a position is the first one of a two-byte
/// character.
/// @param charset  The character set of the Set Attribute order.
bool Screen3270::starts_pair(int position, std::uint8_t charset) const {
  if (charset == kDoubleByteSet) {
    return true;
  }
  // The cells before the position select the characters.
  for (int at = position; at > 0;) {
    const CellRole role = role_at(--at);
    if (role.type != CellRole::Type::Data) {
      return role.type == CellRole::Type::ShiftOut || role.only_double.value_or(false);
    }
  }
  return role_at(-1).only_double.value_or(false);
}

// ---------------------------------------------------------------------------
// The Write command

/// Reads the orders of one Write command and changes the screen.
class Screen3270::Writer {
 public:
  /// @param screen  The screen to change.
  /// @param data    The orders and characters after the Write Control Character.
  Writer(Screen3270& screen, ByteView data) : screen_(screen), data_(data), position_(screen.cursor()) {}

  /// Do all of the orders.
  /// @return BadAddress if the data is not correct. The orders before the
  ///         error stay done.
  CommandResult run() {
    while (at_ < data_.size() && ok_) {
      step(data_[at_++]);
    }
    if (insert_cursor_) {
      screen_.set_cursor(*insert_cursor_);
    }
    return ok_ ? CommandResult::Done : CommandResult::BadAddress;
  }

 private:
  /// The item before the current one. Program Tab needs it.
  enum class Last { Order, Text };

  /// Read one byte.
  /// @return The byte, or 0 and an error if there is no more data.
  std::uint8_t read() {
    if (at_ >= data_.size()) {
      ok_ = false;
      return 0;
    }
    return data_[at_++];
  }

  /// Read a buffer address.
  /// @return The position, or 0 and an error if it is not on the screen.
  int read_address() {
    const int high = read();
    const int low = read();
    int position;
    if (screen_.wide_addresses_) {
      position = high << 8 | low;
    } else if ((high & 0xc0) == 0) {
      position = high << 8 | low;
    } else {
      position = (high & 0x3f) << 6 | (low & 0x3f);
    }
    if (position >= screen_.size()) {
      ok_ = false;
      return 0;
    }
    return position;
  }

  /// Return the cell at the current position.
  Cell& cell() { return screen_.cells_[position_]; }
  /// Go to the next position.
  void advance() { position_ = screen_.next(position_); }

  /// Replace the cell at the current position, and go to the next one.
  void put(const Cell& cell) {
    Cell& old = this->cell();
    screen_.attribute_count_ += static_cast<int>(cell.is_attribute) - static_cast<int>(old.is_attribute);
    old = cell;
    advance();
  }

  /// Write a character with the attributes of the Set Attribute orders.
  void put_character(std::uint8_t code, bool graphic_escape) {
    Cell cell;
    cell.code = code;
    cell.graphic_escape = graphic_escape;
    cell.extended = attributes_;
    put(cell);
  }

  /// Write a field attribute.
  void put_field(std::uint8_t bits, const ExtendedAttributes& extended) {
    Cell cell;
    cell.is_attribute = true;
    cell.field.bits = bits & 0x3f;
    cell.extended = extended;
    put(cell);
  }

  /// Do one order, or write one character.
  void step(std::uint8_t code) {
    Last last = Last::Order;
    bool tab_reached_end = false;
    switch (code) {
      case kStartField: {
        const std::uint8_t bits = read();
        if (ok_) {
          put_field(bits, {});
        }
        break;
      }
      case kStartFieldExtended: start_field_extended(); break;
      case kModifyField: modify_field(); break;
      case kSetBufferAddress: position_ = read_address(); break;
      case kSetAttribute: set_attribute(); break;
      case kInsertCursor: insert_cursor_ = position_; break;
      case kProgramTab: tab_reached_end = program_tab(); break;
      case kRepeatToAddress: repeat_to_address(); break;
      case kEraseUnprotected: erase_unprotected(read_address()); break;
      case kGraphicEscape: {
        const std::uint8_t character = read();
        if (ok_) {
          put_character(character, true);
        }
        last = Last::Text;
        break;
      }
      case kNull:
        put_character(code, false);
        last = Last::Text;
        break;
      default:
        if (code >= 0x40 && code != kEightOnes) {
          put_character(code, false);
          last = Last::Text;
        } else if (is_format_control(code) || (screen_.has_double_byte() && (code == kShiftOut || code == kShiftIn))) {
          put_character(code, false);
        }
        // The terminal ignores a code that is not an order.
        break;
    }
    last_ = last;
    tab_reached_end_ = tab_reached_end;
  }

  /// Do the Start Field Extended order.
  void start_field_extended() {
    std::uint8_t bits = 0;
    ExtendedAttributes extended;
    for (int pairs = read(); pairs > 0 && ok_; --pairs) {
      const std::uint8_t type = read();
      const std::uint8_t value = read();
      if (type == kField) {
        bits = value;
      } else if (std::uint8_t* attribute = extended.find(type)) {
        *attribute = value;
      }
    }
    if (ok_) {
      put_field(bits, extended);
    }
  }

  /// Do the Modify Field order. It changes only the attributes that it names.
  void modify_field() {
    Cell changed = cell();
    for (int pairs = read(); pairs > 0 && ok_; --pairs) {
      const std::uint8_t type = read();
      const std::uint8_t value = read();
      if (type == kField) {
        changed.field.bits = value & 0x3f;
      } else if (std::uint8_t* attribute = changed.extended.find(type)) {
        *attribute = value;
      }
    }
    if (ok_ && cell().is_attribute) {
      put(changed);
    }
  }

  /// Do the Set Attribute order for the characters that follow.
  void set_attribute() {
    const std::uint8_t type = read();
    const std::uint8_t value = read();
    if (type == kResetAll) {
      attributes_ = {};
    } else if (std::uint8_t* attribute = attributes_.find(type)) {
      *attribute = value;
    }
  }

  /// Do the Program Tab order.
  /// @return True if it cleared the screen to the end and found no field.
  bool program_tab() {
    if (cell().is_attribute && !cell().field.is_protected()) {
      advance();
      return false;
    }
    int target = screen_.next_input_field(position_).value_or(0);
    if (target < position_) {
      target = 0;
    }
    const bool clear = last_ == Last::Text || tab_reached_end_;
    if (clear) {
      while (position_ != target && !cell().is_attribute) {
        put(Cell{});
      }
    }
    position_ = target;
    return clear && target == 0;
  }

  /// Do the Repeat to Address order. The same address fills the screen.
  void repeat_to_address() {
    const int end = read_address();
    std::uint8_t code = read();
    const bool graphic_escape = code == kGraphicEscape;
    if (graphic_escape) {
      code = read();
    } else if (screen_.has_double_byte() && screen_.starts_pair(position_, attributes_.charset)) {
      const std::uint8_t second = read();
      // A half of a character cannot be before the address.
      ok_ = ok_ && (screen_.wrap(end - position_) % 2 == 0);
      do {
        if (!ok_) {
          return;
        }
        put_character(code, false);
        put_character(second, false);
      } while (position_ != end);
      return;
    }
    if (!ok_) {
      return;
    }
    do {
      put_character(code, graphic_escape);
    } while (position_ != end);
  }

  /// Do the Erase Unprotected to Address order.
  /// @param end  The address where the order stops.
  void erase_unprotected(int end) {
    if (!ok_) {
      return;
    }
    const auto attribute = screen_.find_attribute(position_);
    bool is_protected = attribute && screen_.cells_[*attribute].field.is_protected();
    do {
      if (cell().is_attribute) {
        is_protected = cell().field.is_protected();
      } else if (!is_protected) {
        cell() = Cell{};
      }
      advance();
    } while (position_ != end);
  }

  Screen3270& screen_;
  ByteView data_;
  std::size_t at_ = 0;
  bool ok_ = true;
  int position_;
  std::optional<int> insert_cursor_;
  ExtendedAttributes attributes_;
  Last last_ = Last::Order;
  bool tab_reached_end_ = false;
};

CommandResult Screen3270::write(ByteView data, bool erased, WriteActions& actions) {
  if (data.empty()) {
    return CommandResult::BadAddress;
  }
  const std::uint8_t control = data[0];
  actions.restore_keyboard = (control & kRestoreKeyboard) != 0;
  actions.sound_alarm = (control & kSoundAlarm) != 0;
  actions.start_printer = (control & kStartPrinter) != 0;
  if (erased && (control & kReset) != 0) {
    set_reply_mode(ReplyMode::Field);
    graphics_.reset();
  }
  if ((control & kResetModified) != 0) {
    for (Cell& cell : cells_) {
      cell.field.bits &= static_cast<std::uint8_t>(~FieldAttribute::kModified);
    }
  }
  const CommandResult result = Writer(*this, data.subspan(1)).run();
  leave_second_byte();
  return result;
}

// ---------------------------------------------------------------------------
// The read commands

Bytes Screen3270::encode_address(int position, int size, bool wide) {
  if (wide || size > kMax12BitSize) {
    return {static_cast<std::uint8_t>(position >> 8), static_cast<std::uint8_t>(position)};
  }
  return {encode6(position >> 6), encode6(position)};
}

Bytes Screen3270::cursor_address() const { return encode_address(cursor(), size(), wide_addresses_); }

/// Add Set Buffer Address and an address to a reply.
void Screen3270::append_address(Bytes& out, int position) const {
  out.push_back(kSetBufferAddress);
  append(out, encode_address(position, size(), wide_addresses_));
}

/// Add a character to a reply. In the Character mode, a change of an
/// attribute comes first.
/// @param out   The reply.
/// @param cell  The character.
/// @param last  The attributes of the characters before. The function changes it.
void Screen3270::append_cell(Bytes& out, const Cell& cell, ExtendedAttributes& last) const {
  bool sends_charset = false;
  if (reply_mode_ == ReplyMode::Character) {
    ExtendedAttributes current = cell.extended;
    for (const std::uint8_t type : reply_types_) {
      const std::uint8_t* value = current.find(type);
      std::uint8_t* sent = last.find(type);
      if (value != nullptr && *value != *sent) {
        out.insert(out.end(), {kSetAttribute, type, *value});
        *sent = *value;
      }
      sends_charset = sends_charset || type == kCharacterSet;
    }
  }
  if (cell.graphic_escape || (cell.extended.charset == kAplSet && !sends_charset)) {
    out.push_back(kGraphicEscape);
  }
  out.push_back(cell.code);
}

Bytes Screen3270::read_modified(bool send_data) const {
  Bytes out;
  ExtendedAttributes last;
  const std::vector<CellPart> parts = cell_parts();
  // A two-byte character is empty only if its two bytes are 0.
  const auto is_empty = [&](int at) {
    switch (parts[at]) {
      case CellPart::Left: return cells_[at].code == 0 && cells_[next(at)].code == 0;
      case CellPart::Right: return cells_[at].code == 0 && cells_[previous(at)].code == 0;
      case CellPart::Dead: return true;
      default: return cells_[at].code == 0;
    }
  };
  const auto append_field = [&](int start, int length) {
    for (int i = 0, at = start; i < length; ++i, at = next(at)) {
      if (!is_empty(at)) {
        append_cell(out, cells_[at], last);
      }
    }
  };
  if (attribute_count_ == 0) {
    if (send_data) {
      append_field(0, size());
    }
    return out;
  }
  for (int position = 0; position < size(); ++position) {
    if (cells_[position].is_attribute && cells_[position].field.is_modified()) {
      const Field field = *field_at(position);
      append_address(out, field.start);
      if (send_data) {
        append_field(field.start, field.length);
      }
    }
  }
  return out;
}

Bytes Screen3270::read_buffer() const {
  Bytes out;
  ExtendedAttributes last;
  for (const Cell& cell : cells_) {
    if (!cell.is_attribute) {
      append_cell(out, cell, last);
    } else if (reply_mode_ == ReplyMode::Field) {
      out.insert(out.end(), {kStartField, encode6(cell.field.bits)});
    } else {
      out.insert(out.end(), {kStartFieldExtended, 1, kField, encode6(cell.field.bits)});
      const std::size_t count = out.size() - 3;
      ExtendedAttributes extended = cell.extended;
      for (const std::uint8_t type :
           {kHighlight, kForeground, kBackground, kCharacterSet, kTransparency, kInputControl}) {
        if (const std::uint8_t value = *extended.find(type); value != 0) {
          out.insert(out.end(), {type, value});
          ++out[count];
        }
      }
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// Light pen and control point text

/// The signs at the start of a field that the light pen can select.
constexpr std::uint8_t kQuestion = 0x6f, kGreater = 0x6e, kAmpersand = 0x50, kSpace = 0x40;

bool Screen3270::can_select(int position) const {
  const auto attribute = find_attribute(position);
  if (!attribute || cells_[position].is_attribute || !cells_[*attribute].field.is_detectable()) {
    return false;
  }
  const std::uint8_t designator = cells_[next(*attribute)].code;
  return designator == kQuestion || designator == kGreater || designator == kNull || designator == kSpace ||
         designator == kAmpersand;
}

std::optional<std::uint8_t> Screen3270::select(int position) {
  if (!can_select(position)) {
    return std::nullopt;
  }
  const int first = next(*find_attribute(position));
  std::uint8_t& designator = cells_[first].code;
  switch (designator) {
    case kQuestion:
      designator = kGreater;
      set_modified(first, true);
      return 0;
    case kGreater:
      designator = kQuestion;
      set_modified(first, false);
      return 0;
    case kNull:
    case kSpace: set_modified(first, true); return kSelectorPen;
    case kAmpersand: set_modified(first, true); return kEnter;
    default: return std::nullopt;
  }
}

/// Move the cursor to the next position. At the end of the screen, move the
/// screen up by one row.
void Screen3270::move_text_cursor() {
  if (cursor() + 1 < size()) {
    set_cursor(cursor() + 1);
    return;
  }
  std::shift_left(cells_.begin(), cells_.end(), columns());
  std::fill(cells_.end() - columns(), cells_.end(), Cell{});
  // The first row can have had field attributes.
  attribute_count_ = static_cast<int>(std::ranges::count_if(cells_, &Cell::is_attribute));
  set_cursor(size() - columns());
}

void Screen3270::write_text(ByteView text) {
  for (const std::uint8_t code : text) {
    if (code == kNewLine) {
      // Clear the remainder of the row.
      do {
        put_code(cursor(), 0);
        move_text_cursor();
      } while (cursor() % columns() != 0);
    } else if (code >= 0x40 && code != kEightOnes) {
      put_code(cursor(), code);
      move_text_cursor();
    }
  }
}

Bytes Screen3270::text_from(int position) const {
  Bytes out;
  for (; position != cursor(); position = next(position)) {
    if (cells_[position].code != 0) {
      out.push_back(cells_[position].code);
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// The picture for the view

Graphics3270& Screen3270::graphics() {
  if (!graphics_) {
    graphics_.emplace(rows(), columns(), *symbols_, codepage_);
  }
  return *graphics_;
}

/// Return the extended attributes of a character. A character attribute has
/// priority over the attribute of the field.
/// @param cell   The cell of the character.
/// @param field  The cell of the field attribute, or nullptr if there is none.
ExtendedAttributes Screen3270::attributes_of(const Cell& cell, const Cell* field) const {
  ExtendedAttributes out = cell.extended;
  if (field != nullptr) {
    for (const std::uint8_t type : {kHighlight, kForeground, kBackground, kCharacterSet, kTransparency}) {
      std::uint8_t& value = *out.find(type);
      if (value == 0) {
        ExtendedAttributes inherited = field->extended;
        value = *inherited.find(type);
      }
    }
  }
  return out;
}

/// Return the symbols that the host selects, or nullptr for the usual
/// characters.
const SymbolSets::Store* Screen3270::symbols_of(const ExtendedAttributes& attributes) const {
  return symbols_ == nullptr || attributes.charset == 0 ? nullptr : symbols_->find(attributes.charset);
}

/// Make one cell for the view.
/// @param position  The position of the cell.
/// @param field     The cell of the field attribute, or nullptr if there is none.
/// @param part      The part of a character in the cell.
DisplayCell Screen3270::display(int position, const Cell* field, CellPart part) const {
  const Cell& cell = cells_[position];
  DisplayCell out;
  out.picture = graphics_ ? graphics_->version(position) : 0;
  if (cell.is_attribute) {
    out.attribute = true;
    return out;
  }
  const FieldAttribute attribute = field != nullptr ? field->field : FieldAttribute{};
  const ExtendedAttributes extended = attributes_of(cell, field);
  const Color base = attribute.is_protected()
                         ? (attribute.is_intense() ? Color::ProtectedIntense : Color::ProtectedNormal)
                         : (attribute.is_intense() ? Color::InputIntense : Color::InputNormal);
  out.foreground = color_of(extended.foreground, base);
  out.background = color_of(extended.background, Color::Neutral);
  out.blink = extended.highlight == kBlink;
  out.reverse = extended.highlight == kReverse;
  out.underline = extended.highlight == kUnderscore;
  out.intense = extended.highlight == kIntensify || attribute.is_intense();
  if (extended.transparency == kOpaque) {
    out.picture = 0;
  }
  if (attribute.is_hidden()) {
    return out;
  }
  if (part != CellPart::Single) {
    if (part == CellPart::Left) {
      show_double(out, cell.code << 8 | cells_[next(position)].code, *codepage_.double_byte(), position);
    }
    return out;
  }
  if (const SymbolSets::Store* const symbols = cell.graphic_escape ? nullptr : symbols_of(extended)) {
    if (symbols->find(cell.code) != nullptr) {
      // The number changes with the symbol, its store and the graphics.
      constexpr std::uint32_t kFactor = 0x01000193;
      out.picture = ((out.picture * kFactor ^ symbols->version) * kFactor ^ symbols->number << 8 ^ cell.code) | 1;
    }
    return out;
  }
  const bool apl = cell.graphic_escape || extended.charset == kAplSet;
  switch (cell.code) {
    case kDuplicate: out.character = U'*'; break;
    case kFieldMark: out.character = U';'; break;
    case kSubstitute: out.character = U'\u25cf'; break;
    default: {
      const char32_t character = apl                      ? apl_to_unicode(cell.code)
                                 : cell.code == kEightOnes ? U'\u25cf'
                                                           : codepage_.to_unicode(cell.code);
      // A code without a character shows as a space.
      out.character = character == 0 || character == U'\u00a0' ? U' ' : character;
      break;
    }
  }
  return out;
}

void Screen3270::render(std::span<DisplayCell> cells) const {
  const auto first = find_attribute(size() - 1);
  const Cell* field = first ? &cells_[*first] : nullptr;
  const std::vector<CellPart> parts = cell_parts();
  for (int position = 0; position < size(); ++position) {
    if (cells_[position].is_attribute) {
      field = &cells_[position];
    }
    cells[position] = display(position, field, parts[position]);
  }
}

CellPicture Screen3270::picture(int position) const {
  CellPicture out(LoadedSymbol::kWidth, LoadedSymbol::kHeight);
  const Cell& cell = cells_[position];
  const auto attribute = find_attribute(position);
  const Cell* const field = attribute ? &cells_[*attribute] : nullptr;
  const ExtendedAttributes extended = cell.is_attribute ? ExtendedAttributes{} : attributes_of(cell, field);
  if (graphics_ && extended.transparency != kOpaque) {
    graphics_->draw(position, out);
  }
  const bool is_visible = !cell.is_attribute && !cell.graphic_escape && !(field != nullptr && field->field.is_hidden());
  const SymbolSets::Store* const symbols = is_visible ? symbols_of(extended) : nullptr;
  const LoadedSymbol* const symbol = symbols != nullptr ? symbols->find(cell.code) : nullptr;
  if (symbol == nullptr) {
    return out;
  }
  // With the neutral color, each plane has its own color. The other colors
  // are for all pixels of the symbol.
  const bool keeps_colors = symbols->has_colors && extended.foreground == kNeutralColor;
  for (int row = 0; row < out.rows; ++row) {
    for (int column = 0; column < out.columns; ++column) {
      const int color = symbol->color_at(column, row);
      if (keeps_colors && extended.highlight == kReverse) {
        out.at(column, row) = static_cast<Color>(color ^ 7);
      } else if (color != 0) {
        out.at(column, row) = keeps_colors ? static_cast<Color>(color) : kInk;
      }
    }
  }
  return out;
}

}  // namespace openpcomm
