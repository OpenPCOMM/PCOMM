// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/field_screen.h"

#include <algorithm>
#include <utility>

#include "double_byte_editor.h"
#include "openpcomm/bidi.h"

namespace openpcomm {

std::optional<Field> FieldScreen::input_field() const {
  if (is_attribute(cursor())) {
    return std::nullopt;
  }
  const auto field = field_at(cursor());
  if (!field) {
    return Field{0, size()};
  }
  return field->is_protected ? std::nullopt : field;
}

int FieldScreen::last_position() const {
  const auto field = field_at(cursor());
  if (!field) {
    return (cursor() / columns() + 1) * columns() - 1;
  }
  return last_in_field(*field);
}

std::vector<int> FieldScreen::path_in_field(int from, int to) const {
  std::vector<int> path{from};
  for (int position = from; position != to;) {
    if (static_cast<int>(path.size()) == size()) {
      return {from};
    }
    position = next_in_field(position);
    path.push_back(position);
  }
  return path;
}

void FieldScreen::shift_right(const std::vector<int>& path, std::size_t count) {
  for (std::size_t to = count - 1; to > 0; --to) {
    copy_cell(path[to], path[to - 1]);
  }
}

std::uint8_t FieldScreen::field_attribute(int position) const {
  const auto field = field_at(position);
  const bool hidden = field && is_hidden(field->start);
  return static_cast<std::uint8_t>((field && field->is_protected ? 0x20 : 0) | (field && field->is_numeric ? 0x10 : 0) |
                                   (hidden ? 0x0c : 0));
}

bool FieldScreen::hides_input() const {
  const auto field = input_field();
  return field && !is_attribute(field->start) && is_hidden(field->start);
}

std::vector<Bytes> FieldScreen::hidden_text() const {
  constexpr std::uint8_t kSpace = 0x40;
  std::vector<Bytes> words;
  bool in_word = false;
  // The state changes only between fields, so find it once for each field.
  int field_end = 0;
  bool secret = false;
  for (int position = 0; position < size(); ++position) {
    if (is_attribute(position)) {
      in_word = false;
      field_end = position + 1;
      secret = false;
      continue;
    }
    if (position >= field_end) {
      const auto field = field_at(position);
      secret = field && !field->is_protected && is_hidden(field->start);
      // A field can wrap, so the end can be before this position.
      field_end = field ? std::min(size(), field->start > position ? size() : field->start + field->length) : position + 1;
      in_word = in_word && secret;
    }
    // The host gets no empty positions, and it can get spaces for them.
    const std::uint8_t code = secret ? code_at(position) : 0;
    if (code == 0 || code == kSpace) {
      in_word = false;
      continue;
    }
    if (!in_word) {
      words.emplace_back();
    }
    words.back().push_back(code);
    in_word = true;
  }
  return words;
}

bool FieldScreen::accepts(int position) const {
  const auto field = field_at(position);
  return !is_attribute(position) && (!field || !field->is_protected);
}

std::optional<int> FieldScreen::field_after(int position) const {
  const auto found = next_input_field(position);
  return found && *found > position ? found : std::nullopt;
}

bool FieldScreen::erase(const Block& block) {
  constexpr std::uint8_t kSpace = 0x40;
  bool found = false;
  const std::vector<CellPart> parts = cell_parts();
  for (int row = block.row; row < block.row + block.rows; ++row) {
    // Go from right to left. Before a character that stays, a position needs
    // a space, because the host does not receive empty positions.
    for (int column = block.column + block.columns - 1; column >= block.column; --column) {
      const int position = row * columns() + column;
      if (!accepts(position) || parts[position] != CellPart::Single) {
        // A two-byte character becomes a two-byte space. Shift Out and Shift
        // In stay.
        if (parts[position] == CellPart::Left && block.contains(row, column + 1) && accepts(position)) {
          put_double(position, next(position), kSpace << 8 | kSpace);
          set_modified(position, true);
          found = true;
        }
        continue;
      }
      const auto field = field_at(position);
      const int last = field ? last_in_field(*field) : (row + 1) * columns() - 1;
      put_code(position, position != last && code_at(next_in_field(position)) != 0 ? kSpace : 0);
      set_modified(position, true);
      found = true;
    }
  }
  return found;
}

Bytes FieldScreen::codes() const {
  Bytes out(static_cast<std::size_t>(size()));
  for (int position = 0; position < size(); ++position) {
    out[position] = code_at(position);
  }
  return out;
}

void FieldScreen::restore(const Bytes& codes) {
  for (int position = 0; position < std::min(size(), static_cast<int>(codes.size())); ++position) {
    if (code_at(position) != codes[position] && accepts(position)) {
      overwrite(position, codes[position]);
    }
  }
}

void FieldScreen::overwrite(int position, std::uint8_t code) {
  put_code(position, code);
  set_modified(position, true);
}

// ---------------------------------------------------------------------------
// Fields from right to left

int FieldScreen::opposite(const Field& field, int position) const {
  const int row = position - position % columns();
  const auto holds = [&](int at) { return wrap(at - field.start) < field.length; };
  int first = position, last = position;
  while (first > row && holds(first - 1)) {
    --first;
  }
  while (last < row + columns() - 1 && holds(last + 1)) {
    ++last;
  }
  return first + last - position;
}

/// Change the order of the cells in each row of a field.
void FieldScreen::mirror_cells(const Field& field) {
  for (int i = 0, position = field.start; i < field.length; ++i, position = next(position)) {
    if (const int other = opposite(field, position); other > position) {
      swap_cells(position, other);
    }
    // For example ( is at the other side of the text, and it becomes ).
    const char32_t character = codepage().to_unicode(code_at(position));
    if (const auto code = codepage().from_unicode(mirrored(character)); mirrored(character) != character && code) {
      change_code(position, *code);
    }
  }
}

bool FieldScreen::turn_field() {
  const auto field = input_field();
  // The parts of a continued field are not one rectangle.
  if (!field || turned_ || has_double_byte() || last_in_field(*field) != wrap(field->start + field->length - 1)) {
    return false;
  }
  mirror_cells(*field);
  turned_ = field;
  set_cursor(opposite(*field, cursor()));
  return true;
}

void FieldScreen::straighten() {
  if (const auto field = std::exchange(turned_, std::nullopt)) {
    mirror_cells(*field);
    if (wrap(cursor() - field->start) < field->length) {
      set_cursor(opposite(*field, cursor()));
    }
  }
}

EditResult FieldScreen::type(std::uint8_t code, bool numeric) {
  const auto field = input_field();
  if (!field) {
    return EditResult::ProtectedField;
  }
  if (field->is_numeric && !numeric) {
    return EditResult::NumericOnly;
  }
  if (has_double_byte()) {
    DoubleByteEditor editor(*this, *field);
    return editor.type(code);
  }
  if (insert_mode_ && code_at(cursor()) != 0) {
    // Move the characters right, into the first empty position.
    const auto path = path_in_field(cursor(), last_position());
    const auto empty = std::ranges::find_if(path, [this](int position) { return code_at(position) == 0; });
    if (empty == path.end()) {
      return EditResult::FieldFull;
    }
    shift_right(path, static_cast<std::size_t>(empty - path.begin()) + 1);
  }
  put_code(cursor(), code);
  finish_edit(next(cursor()));
  return EditResult::Done;
}

/// Mark the field as changed, and move the cursor after a typed character.
/// @param position  The new position of the cursor.
void FieldScreen::finish_edit(int position) {
  set_modified(cursor(), true);
  set_cursor(position);
  skip_attributes();
}

void FieldScreen::skip_attributes() {
  if (!is_attribute(cursor())) {
    return;
  }
  // A protected numeric field sends the cursor to the next input field. The
  // cursor stays at the start of each other type of field.
  for (int count = 0; is_attribute(cursor()) && count < size(); ++count) {
    const auto field = field_at(cursor());
    if (field->is_protected && field->is_numeric) {
      tab();
      return;
    }
    set_cursor(next(cursor()));
  }
}

EditResult FieldScreen::delete_character() {
  const auto field = input_field();
  if (!field) {
    return EditResult::ProtectedField;
  }
  if (has_double_byte()) {
    DoubleByteEditor(*this, *field).erase();
    return EditResult::Done;
  }
  const auto path = path_in_field(cursor(), last_position());
  for (std::size_t to = 0; to + 1 < path.size(); ++to) {
    copy_cell(path[to], path[to + 1]);
  }
  put_code(path.back(), 0);
  set_modified(cursor(), true);
  return EditResult::Done;
}

EditResult FieldScreen::backspace() {
  const auto field = input_field();
  if (!field) {
    return EditResult::ProtectedField;
  }
  if (cursor() == field->start) {
    return EditResult::Done;
  }
  if (has_double_byte()) {
    DoubleByteEditor(*this, *field).backspace();
    return EditResult::Done;
  }
  set_cursor(previous_in_field(cursor()));
  return delete_character();
}

EditResult FieldScreen::erase_to_end_of_field() {
  const auto field = input_field();
  if (!field) {
    return EditResult::ProtectedField;
  }
  if (has_double_byte()) {
    DoubleByteEditor(*this, *field).erase_to_end();
    return EditResult::Done;
  }
  for (const int position : path_in_field(cursor(), last_in_field(*field))) {
    put_code(position, 0);
  }
  set_modified(cursor(), true);
  return EditResult::Done;
}

void FieldScreen::erase_input() {
  if (!field_at(0)) {
    for (int position = 0; position < size(); ++position) {
      put_code(position, 0);
    }
    set_cursor(0);
    return;
  }
  for (int position = 0; position < size(); ++position) {
    if (!is_attribute(position)) {
      continue;
    }
    const auto field = field_at(position);
    if (field && !field->is_protected) {
      for (int i = 0, at = field->start; i < field->length; ++i, at = next(at)) {
        put_code(at, 0);
      }
      set_modified(position, false);
    }
  }
  home();
}

std::optional<int> FieldScreen::next_input_field(int position) const {
  for (int count = 0; count < size(); ++count, position = next(position)) {
    // An input field that has no positions cannot hold the cursor.
    if (is_attribute(position) && !is_attribute(next(position)) && !field_at(position)->is_protected) {
      return next(position);
    }
  }
  return std::nullopt;
}

void FieldScreen::tab() { set_cursor(next_input_field(cursor()).value_or(0)); }

std::optional<int> FieldScreen::previous_input_field(int position) const {
  // Start two positions back, thus the key also leaves the start of a field.
  position = previous(position);
  if (is_attribute(position)) {
    position = previous(position);
  }
  for (int count = 0; count < size(); ++count, position = previous(position)) {
    if (is_attribute(position) && !is_attribute(next(position)) && !field_at(position)->is_protected) {
      return next(position);
    }
  }
  return std::nullopt;
}

void FieldScreen::back_tab() { set_cursor(previous_input_field(cursor()).value_or(0)); }

void FieldScreen::home() {
  // Start at the last position. Its attribute can control position 0.
  set_cursor(next_input_field(size() - 1).value_or(0));
}

void FieldScreen::new_line() {
  int position = wrap((cursor() / columns() + 1) * columns());
  // Go to the next field while the position is not an input position. Stop
  // after one turn around the screen.
  for (int count = 0; count < size(); ++count) {
    const auto field = field_at(position);
    if (!field || (!is_attribute(position) && !field->is_protected)) {
      set_cursor(position);
      return;
    }
    position = is_attribute(position) ? next(position) : wrap(field->start + field->length);
  }
  set_cursor(0);
}

void FieldScreen::move_cursor(int row_count, int column_count) {
  set_cursor(cursor() + row_count * columns() + column_count);
  leave_second_byte(column_count > 0);
}

// ---------------------------------------------------------------------------
// Words

/// Return true if a position shows no character.
bool FieldScreen::is_blank(int position) const {
  constexpr std::uint8_t kSpace = 0x40;
  // The codes below the space are attributes of a 5250 screen and controls.
  return is_attribute(position) || code_at(position) <= kSpace;
}

/// Find the start of a word. The search goes around the screen one time.
/// @param direction  1 for the next word, or -1 for the one before.
int FieldScreen::word_start(int direction) const {
  for (int count = 1; count <= size(); ++count) {
    const int position = wrap(cursor() + direction * count + size());
    if (!is_blank(position) && is_blank(previous(position))) {
      return position;
    }
  }
  return cursor();
}

/// Return the position after the last character in a field. A full field
/// gives its last position.
int FieldScreen::end_of_text(const Field& field) const {
  const auto path = path_in_field(field.start, last_in_field(field));
  std::size_t end = path.size();
  while (end > 0 && is_blank(path[end - 1])) {
    --end;
  }
  return path[std::min(end, path.size() - 1)];
}

/// Return the number of characters from the cursor to the next word of the
/// same field. At the end of the field the number is 0.
int FieldScreen::word_length() const {
  if (has_double_byte()) {
    return DoubleByteEditor(const_cast<FieldScreen&>(*this), *input_field()).word_length();
  }
  int length = 0;
  bool in_space = false;
  for (const int position : path_in_field(cursor(), last_position())) {
    if (in_space && !is_blank(position)) {
      return length;
    }
    in_space = in_space || is_blank(position);
    ++length;
  }
  // Blanks at the end have no function for the user.
  return is_blank(cursor()) ? 0 : length;
}

std::optional<KeySteps> FieldScreen::steps_of(Key key) const {
  const auto field = input_field();
  switch (key) {
    case Key::FastUp: return KeySteps{{}, Key::Up, fast_step()};
    case Key::FastDown: return KeySteps{{}, Key::Down, fast_step()};
    case Key::FastLeft: return KeySteps{{}, Key::Left, fast_step()};
    case Key::FastRight: return KeySteps{{}, Key::Right, fast_step()};
    case Key::NextWord: return KeySteps{word_start(1)};
    case Key::PreviousWord: return KeySteps{word_start(-1)};
    case Key::EndOfField: return KeySteps{field ? end_of_text(*field) : cursor()};
    // Outside an input field, these two keys show the usual error.
    case Key::EraseField: return KeySteps{field ? std::optional(field->start) : std::nullopt, Key::EraseEndOfField, 1};
    case Key::DeleteWord: return KeySteps{{}, Key::Delete, field ? word_length() : 1};
    default: return std::nullopt;
  }
}

}  // namespace openpcomm
