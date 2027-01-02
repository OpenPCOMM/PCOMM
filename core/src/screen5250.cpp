// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/screen5250.h"

#include <algorithm>

#include "openpcomm/archive.h"
#include "ds5250.h"

namespace openpcomm {

namespace {

/// How an attribute looks.
struct Look {
  Color color = Color::Green;
  bool reverse = false;
  bool underline = false;
  bool blink = false;
  bool separator = false;
  bool hidden = false;
};

// The bits of an attribute for a monochrome display, and of an extended
// primary attribute for all displays.
constexpr std::uint8_t kSeparatorBit = 0x10, kBlinkBit = 0x08, kUnderlineBit = 0x04, kIntenseBit = 0x02,
                       kReverseBit = 0x01, kHiddenBits = 0x07;
// This extended attribute stops the last one.
constexpr std::uint8_t kScreenAttribute = 0x80;

/// Change an attribute to its look on a monochrome display.
constexpr Look mono_look(std::uint8_t attribute) {
  Look look;
  look.hidden = (attribute & kHiddenBits) == kHiddenBits;
  look.color = attribute & kIntenseBit ? Color::White : Color::Green;
  look.reverse = attribute & kReverseBit;
  look.underline = attribute & kUnderlineBit;
  look.blink = attribute & kBlinkBit;
  look.separator = attribute & kSeparatorBit;
  return look;
}

/// Change an attribute to its look on a color display.
constexpr Look color_look(std::uint8_t attribute) {
  Look look;
  look.hidden = (attribute & kHiddenBits) == kHiddenBits;
  look.reverse = attribute & kReverseBit;
  look.underline = attribute & kUnderlineBit;
  // Two colors for each group of 8 attributes.
  constexpr Color kColors[4][2] = {{Color::Green, Color::White},
                                   {Color::Red, Color::Red},
                                   {Color::Turquoise, Color::Yellow},
                                   {Color::Pink, Color::Blue}};
  const int group = attribute >> 3 & 3;
  look.color = kColors[group][attribute & kIntenseBit ? 1 : 0];
  look.blink = group == 1 && attribute & kIntenseBit;
  look.separator = group == 2 && !(attribute & kUnderlineBit);
  return look;
}

/// Return the color of an extended foreground color attribute.
constexpr Color extended_color(std::uint8_t attribute) {
  constexpr Color kColors[] = {Color::Black, Color::Blue, Color::Green, Color::Turquoise,
                               Color::Red,   Color::Pink, Color::Yellow, Color::White};
  return kColors[attribute >> 1 & 7];
}

constexpr char32_t kGlyphs[] = {
    0,         U'\u2500', U'\u2502', U'\u250c', U'\u2510', U'\u2514', U'\u2518', U'\u25cb', U'\u25cf',
    U'\u25a1', U'\u25a0', U'\u25b2', U'\u25bc', U'\u25c4', U'\u25ba', U'\u2591', U'\u2588',
    U'[',      U']',
};

/// Return true if a field has only two-byte characters, and their start and
/// end are not in the field.
bool has_outer_marks(const InputField5250& field) {
  return (field.control_word(fcw::kIdeographic).value_or(0) & fcw::kTypeMask) == fcw::kPure;
}

}  // namespace

Screen5250::Screen5250(ScreenSize size, const CodePage& codepage, bool color)
    : FieldScreen(size.rows, size.columns), codepage_(codepage), color_(color), cells_(this->size()) {}

// ---------------------------------------------------------------------------
// The cells

void Screen5250::clear(ScreenSize size) {
  set_size(size.rows, size.columns);
  cells_.assign(this->size(), {});
  hide_line();
  windows_.clear();
  clear_format();
}

void Screen5250::put_code(int position, std::uint8_t code) { put_glyph(position, code, Glyph5250::None); }

void Screen5250::put_glyph(int position, std::uint8_t code, Glyph5250 glyph) {
  Cell5250& cell = cells_[position];
  cell.code = code;
  cell.glyph = static_cast<std::uint8_t>(glyph);
  cell.underline = false;
}

void Screen5250::copy_cell(int to, int from) { put_code(to, cells_[from].code); }

void Screen5250::roll(int top, int bottom, int count) {
  const auto row = [this](int number) { return cells_.begin() + number * columns(); };
  if (count < 0) {
    std::copy(row(top - count), row(bottom + 1), row(top));
  } else if (count > 0) {
    std::copy_backward(row(top), row(bottom + 1 - count), row(bottom + 1));
  }
}

std::uint8_t Screen5250::attribute_before(int position) const {
  while (--position >= 0) {
    if (ds5250::is_attribute(cells_[position].code)) {
      return cells_[position].code;
    }
  }
  return ds5250::kNormal;
}

std::optional<std::uint8_t> Screen5250::shown_attribute(int position) const {
  const std::uint8_t code = code_at(position);
  return ds5250::is_attribute(code) ? std::optional(code) : std::nullopt;
}

/// The positions between two attributes or input fields are a protected field.
std::vector<ShownField> Screen5250::shown_fields() const {
  std::vector<ShownField> out;
  if (fields_.empty()) {
    return out;
  }
  int start = -1;  // The start of a protected field, or -1.
  const auto end_field = [&](int position) {
    if (start >= 0) {
      // A protected field that shows has the attribute X'E0'.
      const bool hidden = is_hidden(start);
      out.push_back({.field = {start, position - start, true, false},
                     .attribute = static_cast<std::uint8_t>(hidden ? 0xa0 : 0xe0),
                     .is_hidden = hidden});
      start = -1;
    }
  };
  for (int position = 0; position < size();) {
    if (const int index = find_field(position); index >= 0 && fields_[index].length > 0) {
      end_field(position);
      out.push_back(fields_[index].shown());
      position = std::max(fields_[index].end(), position + 1);
      continue;
    }
    if (shown_attribute(position)) {
      end_field(position);
    } else if (start < 0) {
      start = position;
    }
    ++position;
  }
  end_field(size());
  return out;
}

bool Screen5250::can_select(int position) const {
  const int index = find_field(position);
  return index >= 0 && !fields_[index].bypass() && fields_[index].pen();
}

bool Screen5250::is_hidden(int position) const {
  return (attribute_before(position) & kHiddenBits) == kHiddenBits;
}

void Screen5250::show_line(int start, std::vector<Cell5250> line) {
  line_start_ = start;
  line_ = std::move(line);
}

/// Return the character that the display shows for a cell.
char32_t Screen5250::character_of(const Cell5250& cell) const {
  if (cell.glyph != 0 && cell.glyph < std::size(kGlyphs)) {
    return kGlyphs[cell.glyph];
  }
  if (cell.code < 0x40) {
    switch (cell.code) {
      case ds5250::kDuplicate: return U'*';
      case ds5250::kFieldMark: return U'\u00af';
      default: return U' ';
    }
  }
  const char32_t character = codepage_.to_unicode(cell.code);
  return character < U' ' ? U' ' : character;
}

/// Change a group of cells to the cells for a view. The first one has the
/// normal attribute.
/// @param parts  The parts of the characters in the cells. An empty list is
///               for one-byte characters.
void Screen5250::render_cells(std::span<const Cell5250> in, std::span<const CellPart> parts,
                              std::span<DisplayCell> out) const {
  const auto look_of = color_ ? color_look : mono_look;
  Look look = look_of(ds5250::kNormal);
  std::uint8_t primary = kScreenAttribute, color = kScreenAttribute;
  for (std::size_t i = 0; i < in.size(); ++i) {
    const Cell5250& cell = in[i];
    DisplayCell& shown = out[i];
    shown = {};
    shown.background = Color::Neutral;
    if (cell.primary != 0) {
      primary = cell.primary;
    }
    if (cell.color != 0) {
      color = cell.color;
    }
    if (ds5250::is_attribute(cell.code)) {
      look = look_of(cell.code);
      shown.attribute = true;
      shown.foreground = look.color;
      continue;
    }
    Look now = look;
    if (primary != kScreenAttribute) {
      const Look extended = mono_look(primary);
      now = {extended.color == Color::White ? Color::White : look.color, extended.reverse, extended.underline,
             extended.blink, extended.separator, false};
    }
    if (color != kScreenAttribute) {
      now.color = extended_color(color);
      now.hidden = false;
    }
    shown.foreground = now.color;
    if (now.hidden) {
      continue;
    }
    const CellPart part = parts.empty() || cell.glyph != 0 ? CellPart::Single : parts[i];
    if (part == CellPart::Single) {
      shown.character = character_of(cell);
    } else if (part == CellPart::Left) {
      show_double(shown, cell.code << 8 | in[i + 1].code, *codepage_.double_byte(), static_cast<int>(i));
    }
    shown.reverse = now.reverse;
    shown.underline = now.underline || cell.underline;
    shown.blink = now.blink;
    shown.separator = now.separator;
  }
}

/// Return the cells with the attribute for the field that has the cursor.
/// @return An empty list if no field changes its attribute.
std::vector<Cell5250> Screen5250::highlighted_cells() const {
  const int index = find_field(cursor());
  if (index < 0 || fields_[first_segment(index)].bypass()) {
    return {};
  }
  const InputField5250& field = fields_[first_segment(index)];
  constexpr std::uint8_t kTypeMask = 0xc0, kColorOnly = 0x80, kHiddenCursor = 0x20, kAttributeBits = 0x1f;
  for (const std::uint16_t word : field.controls) {
    const std::uint8_t type = word & kTypeMask;
    if (word >> 8 != fcw::kHighlight || (type != 0 && (type == kColorOnly) != color_) || type == kTypeMask ||
        (word & kHiddenCursor && (!field.input_output() || field.control_word(fcw::kPen)))) {
      continue;
    }
    std::vector<Cell5250> out = cells_;
    for (int i = first_segment(index); i <= last_segment(index); ++i) {
      const int place = fields_[i].start - 1;
      if (place >= 0 && ds5250::is_attribute(out[place].code)) {
        out[place].code = static_cast<std::uint8_t>(ds5250::kNormal | (word & kAttributeBits));
      }
    }
    return out;
  }
  return {};
}

void Screen5250::render(std::span<DisplayCell> cells) const {
  const std::vector<Cell5250> highlighted = highlighted_cells();
  render_cells(highlighted.empty() ? cells_ : highlighted, has_double_byte() ? cell_parts() : std::vector<CellPart>{},
               cells);
  render_cells(line_, {}, cells.subspan(line_start_, line_.size()));
}

// ---------------------------------------------------------------------------
// The format table

void Screen5250::clear_format(const Header5250& header) {
  fields_.clear();
  header_ = header;
  if (const bool reverse = header.reverse_screen() && codepage_.right_to_left(); reverse || host_reversed_) {
    // The direction that the user selected stays.
    set_right_to_left(reverse);
    host_reversed_ = reverse;
  }
  home_.reset();
}

std::optional<int> Screen5250::add_field(InputField5250 field) {
  if (fields_.size() == kMaxFields) {
    return std::nullopt;
  }
  const auto place = std::ranges::upper_bound(fields_, field.start, {}, &InputField5250::start);
  const auto added = fields_.insert(place, std::move(field));
  return static_cast<int>(added - fields_.begin());
}

int Screen5250::find_field(int position) const {
  const auto after = std::ranges::upper_bound(fields_, position, {}, &InputField5250::start);
  // Only the last text field that starts before the position can have it.
  for (auto field = after; field != fields_.begin();) {
    --field;
    if (!field->control) {
      if (field->contains(position)) {
        return static_cast<int>(field - fields_.begin());
      }
      break;
    }
  }
  const auto control = std::ranges::find_if(
      fields_, [position](const InputField5250& field) { return field.control && field.control->contains(position); });
  return control == fields_.end() ? -1 : static_cast<int>(control - fields_.begin());
}

int Screen5250::find_field_start(int start) const {
  const auto found = std::ranges::find(fields_, start, &InputField5250::start);
  return found == fields_.end() ? -1 : static_cast<int>(found - fields_.begin());
}

int Screen5250::first_segment(int index) const {
  while (index > 0 && (fields_[index].segment() == Segment5250::Middle || fields_[index].segment() == Segment5250::Last)) {
    --index;
  }
  return index;
}

int Screen5250::last_segment(int index) const {
  const int end = static_cast<int>(fields_.size()) - 1;
  while (index < end && (fields_[index].segment() == Segment5250::First || fields_[index].segment() == Segment5250::Middle)) {
    ++index;
  }
  return index;
}

int Screen5250::field_from_number(int number) const {
  for (int i = 0; i < static_cast<int>(fields_.size()); ++i) {
    if (number_of_field(i) == number) {
      return i;
    }
  }
  return -1;
}

int Screen5250::number_of_field(int index) const {
  int number = 0;
  for (int i = 0; i <= index; ++i) {
    const InputField5250& field = fields_[i];
    const bool scroll_bar = field.control && field.control->type() == Control5250::Type::ScrollBar;
    number += first_segment(i) == i && !scroll_bar;
  }
  return number;
}

bool Screen5250::any_modified() const { return std::ranges::any_of(fields_, &InputField5250::modified); }

void Screen5250::mark_field(int index, bool modified) {
  for (int i = first_segment(index), last = last_segment(index); i <= last; ++i) {
    std::uint16_t& format = fields_[i].format;
    format = static_cast<std::uint16_t>(modified ? format | ffw::kModified : format & ~ffw::kModified);
  }
}

void Screen5250::set_modified(int position, bool modified) {
  if (const int index = find_field(position); index >= 0) {
    mark_field(index, modified);
  }
}

bool Screen5250::can_enter(int index) const {
  const InputField5250& field = fields_[index];
  return !field.bypass() && (!field.control || field.control->cursor_position(false)) &&
         in_cursor_area(entry_position(index));
}

// ---------------------------------------------------------------------------
// The data for the host

/// Return the fields in the order that the host wants.
/// @return The index of the first part of each field. No value if the order
///         has no end.
std::optional<std::vector<int>> Screen5250::read_order() const {
  constexpr int kLastField = 0xff;
  std::vector<int> out;
  if (header_.first_field == 0) {
    for (int i = 0; i < static_cast<int>(fields_.size()); ++i) {
      if (first_segment(i) == i) {
        out.push_back(i);
      }
    }
    return out;
  }
  for (int number = header_.first_field; number != kLastField;) {
    const int index = field_from_number(number);
    if (index < 0) {
      break;
    }
    if (out.size() == fields_.size()) {
      return std::nullopt;
    }
    out.push_back(index);
    number = fields_[index].control_word(fcw::kResequence).value_or(number + 1);
  }
  return out;
}

/// Add the data of one field.
/// @param out     The data that changes.
/// @param index   The first part of the field.
/// @param format  The format.
void Screen5250::append_field(Bytes& out, int index, ReadFormat5250 format) const {
  // A field without Shift Out and Shift In has this code before its address.
  constexpr std::uint8_t kDoubleByteAddress = 0x04;
  const InputField5250& field = fields_[index];
  const bool all = format == ReadFormat5250::All;
  const auto append_address = [&](int position) {
    append(out, Bytes{ds5250::kSetAddress, static_cast<std::uint8_t>(position / columns() + 1),
                      static_cast<std::uint8_t>(position % columns() + 1)});
  };
  if (field.control) {
    if (!all) {
      append_address(field.control->address());
    }
    append(out, field.control->data());
    return;
  }

  if (double_byte_use_of(index) != DoubleByteUse::None) {
    if (!all) {
      append_address(field.start);
      if (has_outer_marks(field)) {
        out[out.size() - 3] = kDoubleByteAddress;
      }
    }
    append(out, double_byte_text(index, format));
    return;
  }
  Bytes text = field_text(index);
  if (field.control_word(fcw::kTransparent)) {
    if (!all) {
      append_address(field.start);
      out.push_back(ds5250::kTransparentData);
      append16(out, static_cast<int>(text.size()));
    }
    append(out, text);
    return;
  }
  const std::size_t length = text.size();
  if (field.is_signed() && length > 1) {
    // The sign goes into the zone of the last digit.
    const bool negative = text.back() == ds5250::kMinus;
    text.pop_back();
    if (negative) {
      text.back() = (text.back() & 0x0f) | 0xd0;
    }
  } else if (field.word_wrap()) {
    std::erase(text, 0);
    if (all) {
      text.resize(length, 0);
      append(out, text);
      return;
    }
  }
  if (const auto highlight = field.control_word(fcw::kHighlight);
      highlight && field.input_output() && *highlight & 0x20) {
    text.resize(1);
  }
  if (!all) {
    append_address(field.start);
    while (!text.empty() && text.back() == 0) {
      text.pop_back();
    }
  }
  if (format != ReadFormat5250::Alternate) {
    std::ranges::replace(text, std::uint8_t{0}, ds5250::kBlank);
  }
  append(out, text);
}

std::optional<Bytes> Screen5250::read_fields(ReadFormat5250 format) const {
  const auto order = read_order();
  if (!order) {
    return std::nullopt;
  }
  Bytes out;
  for (const int index : *order) {
    if (format == ReadFormat5250::All || fields_[index].modified()) {
      append_field(out, index, format);
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// Windows and the cursor

const Window5250* Screen5250::cursor_window() const {
  return windows_.empty() || !windows_.back().restrict_cursor ? nullptr : &windows_.back();
}

bool Screen5250::on_window_border(int position) const {
  if (windows_.empty()) {
    return false;
  }
  const Window5250& window = windows_.back();
  const int row = position / columns() - window.first_row();
  return row >= 0 && row < window.depth && position % columns() == window.first_column() + window.width;
}

bool Screen5250::in_cursor_area(int position) const {
  const Window5250* window = cursor_window();
  if (window == nullptr) {
    return true;
  }
  const int row = position / columns() - window->first_row(), column = position % columns() - window->first_column();
  return row >= 0 && row < window->depth && column >= 0 && column < window->width;
}

/// Return the position of the cursor when it enters a field.
/// @param index  The field.
/// @param last   True if the user comes from the fields after it.
int Screen5250::entry_position(int index, bool last) const {
  const InputField5250& field = fields_[index];
  return field.control ? field.control->cursor_position(last).value_or(field.start) : field.start;
}

void Screen5250::draw_control(int index) {
  // The control can be the last owner of itself while it draws.
  if (const auto control = fields_[index].control) {
    control->draw(*this);
  }
}

int Screen5250::home_position() const {
  if (home_) {
    return *home_;
  }
  return next_input_field(-1).value_or(0);
}

std::optional<int> Screen5250::next_input_field(int position) const {
  if (const int index = position < 0 ? -1 : find_field(position); index >= 0) {
    position = fields_[first_segment(index)].start;
  }
  std::optional<int> first;
  for (int i = 0; i < static_cast<int>(fields_.size()); ++i) {
    if (first_segment(i) != i || !can_enter(i)) {
      continue;
    }
    if (fields_[i].start > position) {
      return entry_position(i);
    }
    if (!first) {
      first = entry_position(i);
    }
  }
  return first;
}

std::optional<int> Screen5250::previous_input_field(int position) const {
  if (const int index = find_field(position); index >= 0) {
    const int start = fields_[first_segment(index)].start;
    if (!fields_[index].control && position != start && can_enter(index)) {
      return start;
    }
    position = start;
  }
  std::optional<int> last;
  for (int i = static_cast<int>(fields_.size()) - 1; i >= 0; --i) {
    if (first_segment(i) != i || !can_enter(i)) {
      continue;
    }
    if (fields_[i].start < position) {
      return entry_position(i, true);
    }
    if (!last) {
      last = entry_position(i, true);
    }
  }
  return last;
}

void Screen5250::new_line() {
  const int row_start = (cursor() / columns() + 1) * columns();
  // Find the first position of an input field after the row. Then search
  // from the start of the screen.
  for (const int from : {row_start, 0}) {
    std::optional<int> best;
    for (int i = 0; i < static_cast<int>(fields_.size()); ++i) {
      if (!can_enter(i)) {
        continue;
      }
      const InputField5250& field = fields_[i];
      const int place = field.control ? entry_position(i) : std::max(from, field.start);
      if (place >= from && (field.control || place < field.end()) && (!best || place < *best)) {
        best = place;
      }
    }
    if (best) {
      set_cursor(*best);
      return;
    }
  }
  home();
}

void Screen5250::step_cursor(int row_count, int column_count) {
  const Window5250* window = cursor_window();
  for (int i = 0; i < size(); ++i) {
    if (window == nullptr || !in_cursor_area(cursor())) {
      move_cursor(row_count, column_count);
    } else {
      // The positions in the window are a small screen that wraps.
      const int top = window->first_row(), left = window->first_column(), count = window->depth * window->width;
      const int place = (cursor() / columns() - top + row_count) * window->width + cursor() % columns() - left + column_count;
      const int wrapped = (place % count + count) % count;
      set_cursor((top + wrapped / window->width) * columns() + left + wrapped % window->width);
    }
    const int index = find_field(cursor());
    if (!header_.input_only_cursor() || (index >= 0 && can_enter(first_segment(index)))) {
      return;
    }
  }
}

// ---------------------------------------------------------------------------
// Editing

std::optional<Field> Screen5250::field_at(int position) const {
  if (const int index = find_field(position); index >= 0) {
    const InputField5250& field = fields_[first_segment(index)];
    return Field{field.start, field.length, field.bypass() || field.control, false};
  }
  return Field{position, 1, true, false};
}

int Screen5250::last_in_field(const Field& field) const {
  const int index = find_field(field.start);
  const InputField5250& last = fields_[last_segment(index)];
  // The sign of a number is not a place for a digit.
  return last.end() - (last.is_signed() && last.length > 1 ? 2 : 1);
}

bool Screen5250::is_sign_position(int position) const {
  const int index = find_field(position);
  return index >= 0 && fields_[index].is_signed() && position == fields_[index].end() - 1;
}

int Screen5250::next_in_field(int position) const {
  const int index = find_field(position);
  if (index >= 0 && position == fields_[index].end() - 1 && index < last_segment(index)) {
    return fields_[index + 1].start;
  }
  return next(position);
}

int Screen5250::previous_in_field(int position) const {
  const int index = find_field(position);
  if (index >= 0 && position == fields_[index].start && index > first_segment(index)) {
    return fields_[index - 1].end() - 1;
  }
  return previous(position);
}

std::vector<int> Screen5250::field_positions(int index) const {
  std::vector<int> out;
  for (int i = first_segment(index), last = last_segment(index); i <= last; ++i) {
    for (int position = fields_[i].start; position < fields_[i].end(); ++position) {
      out.push_back(position);
    }
  }
  return out;
}

Bytes Screen5250::field_text(int index) const {
  Bytes out;
  for (const int position : field_positions(index)) {
    out.push_back(code_at(position));
  }
  return out;
}

/// Return the lines of a field for word wrap: its parts, or its rows.
std::vector<LineSpan> Screen5250::field_lines(int index) const {
  std::vector<LineSpan> out;
  for (int i = first_segment(index), last = last_segment(index); i <= last; ++i) {
    for (int start = fields_[i].start; start < fields_[i].end();) {
      const int end = std::min((start / columns() + 1) * columns(), fields_[i].end());
      out.push_back({start, end - start});
      start = end;
    }
  }
  return out;
}

bool Screen5250::write_field(int index, ByteView text) {
  const std::vector<int> positions = field_positions(index);
  if (text.size() > positions.size() && double_byte_use_of(index) == DoubleByteUse::None) {
    return false;
  }
  for (const int position : positions) {
    put_code(position, 0);
  }
  if (double_byte_use_of(index) != DoubleByteUse::None) {
    return write_double_byte(index, text);
  }
  if (!fields_[first_segment(index)].word_wrap()) {
    for (std::size_t i = 0; i < text.size(); ++i) {
      put_code(positions[i], text[i]);
    }
    return true;
  }
  Bytes words(text.begin(), text.end());
  std::erase(words, 0);
  const auto places = lay_out_words(words, field_lines(index));
  for (std::size_t i = 0; i < words.size(); ++i) {
    put_code((*places)[i], words[i]);
  }
  return true;
}

/// Return the number of characters, without nulls, between the start of a
/// field and the cursor.
std::size_t Screen5250::characters_before_cursor(int index) const {
  std::size_t out = 0;
  for (const int position : field_positions(index)) {
    if (position == cursor()) {
      break;
    }
    out += code_at(position) != 0;
  }
  return out;
}

/// Write a changed text to a field with word wrap.
/// @param index           The field.
/// @param text            The characters without nulls.
/// @param cursor_in_text  The character that gets the cursor.
PutResult5250 Screen5250::rewrap(int index, ByteView text, std::size_t cursor_in_text) {
  const auto lines = field_lines(index);
  const auto places = lay_out_words(text, lines);
  if (!places) {
    return PutResult5250::NoSpace;
  }
  write_field(index, text);
  const int last = lines.back().start + lines.back().length - 1;
  const int place = (*places)[cursor_in_text];
  set_cursor(std::min(place, last));
  return place > last ? PutResult5250::LastPosition : PutResult5250::Done;
}

/// Return true if a word starts in one line of a field and continues in the
/// next line.
bool Screen5250::word_crosses_line(int index) const {
  const auto lines = field_lines(index);
  for (std::size_t i = 0; i + 1 < lines.size(); ++i) {
    int last = lines[i].start + lines[i].length - 1;
    while (last > lines[i].start && code_at(last) == 0) {
      --last;
    }
    if (code_at(last) > ds5250::kBlank && code_at(lines[i + 1].start) > ds5250::kBlank) {
      return true;
    }
  }
  return false;
}

PutResult5250 Screen5250::put_character(std::uint8_t code) {
  if (has_double_byte()) {
    return put([&] { return std::optional(type(code, true)); });
  }
  const int index = find_field(cursor());
  const bool words = fields_[first_segment(index)].word_wrap();
  mark_field(index, true);
  if (words && insert_mode()) {
    Bytes text = field_text(index);
    std::erase(text, 0);
    const std::size_t place = characters_before_cursor(index);
    text.insert(text.begin() + static_cast<std::ptrdiff_t>(place), code);
    return rewrap(index, text, place + 1);
  }
  const int last = last_position();
  if (insert_mode()) {
    if (code_at(last) != 0) {
      return PutResult5250::NoSpace;
    }
    const auto path = path_in_field(cursor(), last);
    shift_right(path, path.size());
  }
  put_code(cursor(), code);
  if (words && word_crosses_line(index)) {
    const std::size_t place = characters_before_cursor(index);
    Bytes text = field_text(index);
    std::erase(text, 0);
    return rewrap(index, text, place + 1);
  }
  if (cursor() == last) {
    return PutResult5250::LastPosition;
  }
  set_cursor(next_in_field(cursor()));
  return PutResult5250::Done;
}

/// Type a character with the functions for two-byte characters.
/// @param type  The function. It gives no value if the host does not have the
///              character.
template <typename Type>
PutResult5250 Screen5250::put(Type type) {
  const int before = cursor(), field = first_segment(find_field(before));
  const std::optional<EditResult> result = type();
  if (!result) {
    return PutResult5250::Unknown;
  }
  if (*result != EditResult::Done) {
    return *result == EditResult::FieldFull ? PutResult5250::NoSpace : PutResult5250::WrongSet;
  }
  const int after = find_field(cursor());
  if (after < 0 || first_segment(after) != field || cursor() <= before) {
    set_cursor(before);
    return PutResult5250::LastPosition;
  }
  return PutResult5250::Done;
}

PutResult5250 Screen5250::put_unicode(char32_t character) {
  if (has_double_byte()) {
    return put([&] { return type_character(character, codepage_, true); });
  }
  const auto code = codepage_.from_unicode(character);
  return code ? put_character(*code) : PutResult5250::Unknown;
}

void Screen5250::delete_at_cursor() {
  const int index = find_field(cursor());
  if (has_double_byte() || !fields_[first_segment(index)].word_wrap()) {
    delete_character();
    return;
  }
  mark_field(index, true);
  Bytes text = field_text(index);
  std::erase(text, 0);
  const std::size_t place = characters_before_cursor(index);
  if (code_at(cursor()) != 0) {
    text.erase(text.begin() + static_cast<std::ptrdiff_t>(place));
    rewrap(index, text, place);
  }
}

// ---------------------------------------------------------------------------
// Two-byte characters

/// Return the function of a position for the two-byte characters.
FieldScreen::CellRole Screen5250::role_at(int position) const {
  if (position < 0) {
    return {};
  }
  const Cell5250& cell = cells_[position];
  CellRole out;
  if (cell.double_byte != 0) {
    out.only_double = cell.double_byte == ds5250::kDoubleByteStart;
  }
  out.type = ds5250::is_attribute(cell.code) ? CellRole::Type::Attribute
             : cell.code == kShiftOut      ? CellRole::Type::ShiftOut
             : cell.code == kShiftIn       ? CellRole::Type::ShiftIn
                                           : CellRole::Type::Data;
  return out;
}

/// Return how a field marks its two-byte characters.
/// @param index  The field, or -1.
DoubleByteUse Screen5250::double_byte_use_of(int index) const {
  const auto word = index < 0 ? std::nullopt : fields_[first_segment(index)].control_word(fcw::kIdeographic);
  if (!word || !has_double_byte()) {
    return DoubleByteUse::None;
  }
  return (*word & fcw::kOpen) != 0     ? DoubleByteUse::Shifted
         : (*word & fcw::kEither) != 0 ? DoubleByteUse::Either
                                       : DoubleByteUse::Only;
}

void Screen5250::start_double_byte(int index) {
  const InputField5250& field = fields_[index];
  if (double_byte_use_of(index) != DoubleByteUse::Only) {
    return;
  }
  if (!has_outer_marks(fields_[first_segment(index)])) {
    put_code(field.start, kShiftOut);
    put_code(field.end() - 1, kShiftIn);
    return;
  }
  cells_[field.start].double_byte = ds5250::kDoubleByteStart;
  if (field.end() < size()) {
    cells_[field.end()].double_byte = ds5250::kDoubleByteEnd;
  }
}

/// Write the text of the host to a field for two-byte characters.
/// @param index  The first part of the field.
/// @param text   The characters, with Shift Out and Shift In.
/// @return False if the text is too long.
bool Screen5250::write_double_byte(int index, ByteView text) {
  const bool marks = !has_outer_marks(fields_[index]);
  if (!marks) {
    // The extended attributes for the start and the end are around the text.
    constexpr std::size_t kMarkLength = 3;
    text = text.size() < 2 * kMarkLength ? ByteView{} : text.subspan(kMarkLength, text.size() - 2 * kMarkLength);
  }
  const bool only = double_byte_use_of(index) == DoubleByteUse::Only || (!text.empty() && text[0] == kShiftOut &&
                    double_byte_use_of(index) == DoubleByteUse::Either);
  const int last = last_segment(index);
  // The next free position, and the end of the current part.
  int part = index, at = fields_[index].start, end = fields_[index].end();
  bool open = false;
  const auto next_part = [&] {
    if (open) {
      put_code(only ? end - 1 : at, kShiftIn);
      open = false;
    }
    if (++part > last) {
      return false;
    }
    at = fields_[part].start;
    end = fields_[part].end();
    return true;
  };
  bool shifted = !marks;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (marks && (text[i] == kShiftOut || text[i] == kShiftIn)) {
      shifted = text[i] == kShiftOut;
      if (!shifted && open && !only) {
        put_code(at++, kShiftIn);
        open = false;
      }
      continue;
    }
    if (!shifted) {
      if (at == end && !next_part()) {
        return false;
      }
      put_code(at++, text[i]);
      continue;
    }
    if (i + 1 == text.size()) {
      return false;
    }
    // A character needs its two bytes and the marks around it.
    const int needed = marks ? (open ? 3 : 4) : 2;
    if (end - at < needed && !next_part()) {
      return false;
    }
    if (marks && !open) {
      put_code(at++, kShiftOut);
      open = true;
    }
    put_code(at++, text[i]);
    put_code(at++, text[++i]);
  }
  while (next_part()) {
    if (only && marks) {
      put_code(at++, kShiftOut);
      open = true;
    }
  }
  return true;
}

/// Return the text of a field for two-byte characters for the host. The
/// Shift Out and Shift In between the parts of a field are not in it.
Bytes Screen5250::double_byte_text(int index, ReadFormat5250 format) const {
  const std::vector<CellPart> parts = cell_parts();
  const std::vector<int> positions = field_positions(index);
  Bytes out;
  for (std::size_t i = 0; i < positions.size(); ++i) {
    const int at = positions[i];
    const bool starts_part = i > 0 && at != positions[i - 1] + 1;
    if (starts_part && parts[at] == CellPart::ShiftOut && !out.empty() && out.back() == kShiftIn) {
      out.pop_back();
      continue;
    }
    std::uint8_t code = code_at(at);
    const bool empty = parts[at] == CellPart::Left    ? code == 0 && code_at(at + 1) == 0
                       : parts[at] == CellPart::Right ? code == 0 && code_at(at - 1) == 0
                                                      : code == 0;
    if (empty && format != ReadFormat5250::Alternate) {
      // The empty end of a field goes away later.
      const bool at_end = std::all_of(positions.begin() + static_cast<std::ptrdiff_t>(i), positions.end(),
                                      [this](int position) { return code_at(position) == 0; });
      code = at_end && format == ReadFormat5250::Modified ? 0 : ds5250::kBlank;
    }
    out.push_back(code);
  }
  while (format != ReadFormat5250::All && !out.empty() && out.back() == 0) {
    out.pop_back();
  }
  out.resize(format == ReadFormat5250::All ? positions.size() : out.size(), 0);
  return out;
}

void Screen5250::null_fields(bool only_modified) {
  for (int i = 0; i < static_cast<int>(fields_.size()); ++i) {
    const InputField5250& field = fields_[i];
    if (!field.bypass() && !field.control && (field.modified() || !only_modified)) {
      // The Shift Out and Shift In around a field with only two-byte
      // characters stay.
      const DoubleByteUse use = double_byte_use_of(i);
      const bool keeps_marks =
          use == DoubleByteUse::Only || (use == DoubleByteUse::Either && code_at(field.start) == kShiftOut);
      for (int position = field.start; position < field.end(); ++position) {
        if (!keeps_marks || (code_at(position) != kShiftOut && code_at(position) != kShiftIn)) {
          put_code(position, 0);
        }
      }
    }
  }
}

void Screen5250::erase_input() {
  null_fields(true);
  home();
}

// ---------------------------------------------------------------------------
// The saved screen

void Screen5250::archive(Archive& archive, std::span<const ScreenSize> sizes) {
  ScreenSize size = screen_size();
  archive.value(size.rows);
  archive.value(size.columns);
  if (archive.loading()) {
    if (std::ranges::find(sizes, size) == sizes.end()) {
      archive.fail();
      return;
    }
    clear(size);
  }
  const auto plane = [&](auto member) {
    archive.plane(
        this->size(), [&](int i) { return static_cast<std::uint8_t>(cells_[i].*member); },
        [&](int i, std::uint8_t byte) { cells_[i].*member = static_cast<std::decay_t<decltype(cells_[i].*member)>>(byte); });
  };
  plane(&Cell5250::code);
  plane(&Cell5250::primary);
  plane(&Cell5250::color);
  plane(&Cell5250::glyph);
  plane(&Cell5250::underline);
  plane(&Cell5250::double_byte);

  archive.value(header_.flags);
  archive.value(header_.first_field);
  archive.value(header_.error_row);
  for (std::uint8_t& keys : header_.command_keys) {
    archive.value(keys);
  }
  const int last = this->size() - 1;
  archive.list(fields_, [&](InputField5250& field) {
    field.archive(archive, size);
    if (field.start < 0 || field.length < 1 || field.end() > this->size()) {
      archive.fail();
    }
  });
  archive.list(windows_, [&](Window5250& window) {
    archive.range(window.row, 0, rows());
    archive.range(window.column, -1, columns());
    archive.range(window.depth, 1, rows());
    archive.range(window.width, 1, columns());
    archive.value(window.restrict_cursor);
    archive.value(window.pull_down);
  });
  int home = home_.value_or(-1);
  archive.range(home, -1, last);
  home_ = home < 0 ? std::nullopt : std::optional(home);
  int place = cursor();
  archive.range(place, 0, last);
  set_cursor(place);
  bool insert = insert_mode();
  archive.value(insert);
  set_insert_mode(insert);
}

}  // namespace openpcomm
