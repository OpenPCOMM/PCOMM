// SPDX-License-Identifier: AGPL-3.0-only
#include "double_byte_editor.h"

#include <algorithm>

#include "openpcomm/codepage.h"

namespace openpcomm {

namespace {
constexpr std::uint8_t kSpace = 0x40;
}

// ---------------------------------------------------------------------------
// The parts of the characters on a screen

std::vector<CellPart> FieldScreen::cell_parts() const {
  std::vector<CellPart> out(static_cast<std::size_t>(size()), CellPart::Single);
  if (!has_double_byte()) {
    return out;
  }
  bool only_double = role_at(-1).only_double.value_or(false);
  bool shifted = false;
  int left = -1;  // The first byte that has no second byte yet.
  const auto close = [&] {
    if (left >= 0) {
      out[left] = CellPart::Dead;
      left = -1;
    }
  };
  for (int position = 0; position < size(); ++position) {
    const CellRole role = role_at(position);
    if (role.only_double && *role.only_double != only_double) {
      close();
      only_double = *role.only_double;
      shifted = false;
    }
    if (role.type != CellRole::Type::Data) {
      close();
      shifted = role.type == CellRole::Type::ShiftOut;
      out[position] = shifted                                  ? CellPart::ShiftOut
                      : role.type == CellRole::Type::ShiftIn ? CellPart::ShiftIn
                                                               : CellPart::Single;
    } else if (!only_double && !shifted && !role.is_double) {
      close();
    } else if (left >= 0) {
      out[left] = CellPart::Left;
      out[position] = CellPart::Right;
      left = -1;
    } else {
      left = position;
    }
  }
  close();
  return out;
}

void FieldScreen::put_double(int left, int right, std::uint16_t code) {
  put_code(left, static_cast<std::uint8_t>(code >> 8));
  put_code(right, static_cast<std::uint8_t>(code));
}

void FieldScreen::show_double(DisplayCell& cell, int code, const DoubleBytePage& page, int position) const {
  constexpr int kDuplicate = 0x1c, kFieldMark = 0x1e;
  const char32_t character = code == kDuplicate   ? U'\uff0a'
                             : code == kFieldMark ? U'\uff1b'
                                                  : page.to_unicode(static_cast<std::uint16_t>(code));
  if (character != 0 && character != U'\u3000') {
    cell.character = character;
    // The other half of a character in the last column is in the next row.
    cell.wide = (position + 1) % columns() != 0;
  }
}

void FieldScreen::leave_second_byte(bool forward) {
  if (has_double_byte() && cell_parts()[cursor()] == CellPart::Right) {
    set_cursor(forward ? next(cursor()) : previous(cursor()));
  }
}

EditResult FieldScreen::type_double(std::uint16_t code) {
  const auto field = input_field();
  if (!field) {
    return EditResult::ProtectedField;
  }
  return has_double_byte() ? DoubleByteEditor(*this, *field).type_double(code) : EditResult::WrongSet;
}

std::optional<EditResult> FieldScreen::type_character(char32_t character, const CodePage& codepage, bool numeric) {
  const DoubleBytePage* const pairs = codepage.double_byte();
  const auto wide = [&](char32_t c) { return pairs != nullptr && c != 0 ? pairs->from_unicode(c) : std::nullopt; };
  if (const auto code = codepage.from_unicode(character)) {
    const EditResult result = type(*code, numeric);
    const auto pair = result == EditResult::WrongSet ? wide(full_width(character)) : std::nullopt;
    return pair ? type_double(*pair) : result;
  }
  const auto pair = wide(character);
  return pair ? std::optional(type_double(*pair)) : std::nullopt;
}

// ---------------------------------------------------------------------------
// The editor

FieldScreen::DoubleByteEditor::DoubleByteEditor(FieldScreen& screen, const Field& field)
    : screen_(screen), use_(screen.double_byte_use()) {
  // On a screen without fields, a change stays in the row of the cursor.
  const bool has_fields = screen.field_at(screen.cursor()).has_value();
  const bool one_part = use_ != DoubleByteUse::Only && use_ != DoubleByteUse::Either;
  const int last = screen.last_position();
  bool found = false;
  for (int at = has_fields ? field.start : last - screen.columns() + 1;; at = screen.next_in_field(at)) {
    // In a field with parts, text with one-byte characters stays in its part.
    if (one_part && !positions_.empty() && at != screen.next(positions_.back())) {
      if (found) {
        break;
      }
      positions_.clear();
    }
    if (at == screen.cursor()) {
      cursor_ = size();
      found = true;
    }
    positions_.push_back(at);
    if (at == last) {
      break;
    }
  }
  refresh();
  if (part(cursor_) == CellPart::Right) {
    --cursor_;
  }
}

/// Read the parts again after a change.
void FieldScreen::DoubleByteEditor::refresh() {
  const std::vector<CellPart> parts = screen_.cell_parts();
  parts_.resize(positions_.size());
  std::ranges::transform(positions_, parts_.begin(), [&](int position) { return parts[position]; });
  // On a screen without fields, one half of a character can be in a different
  // row. Use the half in this row as a one-byte character.
  if (parts_.front() == CellPart::Right) {
    parts_.front() = CellPart::Single;
  }
  if (parts_.back() == CellPart::Left) {
    parts_.back() = CellPart::Single;
  }
}

/// Return true if the field cannot have one-byte characters now.
bool FieldScreen::DoubleByteEditor::has_only_pairs() const {
  return use_ == DoubleByteUse::Only || (use_ == DoubleByteUse::Either && part(0) == CellPart::ShiftOut);
}

/// Return the places of the two-byte characters, from a place to the end.
std::vector<int> FieldScreen::DoubleByteEditor::pairs_from(int place) const {
  std::vector<int> out;
  for (; place < size(); ++place) {
    if (is_pair(place)) {
      out.push_back(place);
    }
  }
  return out;
}

/// Copy a two-byte character from one place to another one.
void FieldScreen::DoubleByteEditor::copy_pair(int to, int from) {
  screen_.copy_cell(positions_[to], positions_[from]);
  screen_.copy_cell(positions_[to + 1], positions_[from + 1]);
}

/// Move cells to the right, over empty positions that are not between Shift
/// Out and Shift In.
/// @param place  The place for the new cells.
/// @param count  The number of new cells.
/// @return False if there are not sufficient empty positions.
bool FieldScreen::DoubleByteEditor::make_space(int place, int count) {
  int to = place;
  for (int found = 0; to < size(); ++to) {
    found += part(to) == CellPart::Single && code(to) == 0;
    if (found == count) {
      break;
    }
  }
  if (to >= size()) {
    return false;
  }
  for (int from = to; to >= place + count; --to) {
    while (part(from) == CellPart::Single && code(from) == 0) {
      --from;
    }
    screen_.copy_cell(positions_[to], positions_[from--]);
  }
  return true;
}

/// Remove cells and move the remainder left.
void FieldScreen::DoubleByteEditor::remove(int place, int count) {
  for (int to = place; to < size(); ++to) {
    if (to + count < size()) {
      screen_.copy_cell(positions_[to], positions_[to + count]);
    } else {
      put(to, 0);
    }
  }
}

/// Repair the cells after a one-byte character that replaced a part of the
/// two-byte characters.
/// @param place  The first place that did not change.
void FieldScreen::DoubleByteEditor::continue_single(int place) {
  if (is_pair(place) && is_pair(place + 2)) {
    put(place, kSpace);
    put(place + 1, kShiftOut);
    return;
  }
  // No character stays before the Shift In, thus it is not necessary.
  for (; part(place) == CellPart::Left || part(place) == CellPart::Right || part(place) == CellPart::ShiftIn; ++place) {
    put(place, kSpace);
    if (part(place) == CellPart::ShiftIn) {
      return;
    }
  }
}

/// Repair the cells after a two-byte character that replaced other cells.
/// @param place  The first place that did not change.
void FieldScreen::DoubleByteEditor::continue_double(int place) {
  switch (part(place)) {
    case CellPart::Single: put(place, kShiftIn); break;
    // One half of a character, or a Shift Out that has no function now.
    case CellPart::Right:
    case CellPart::ShiftOut: remove(place, 1); break;
    default: break;
  }
}

/// End an edit that typed a character.
/// @param place  The new place of the cursor.
EditResult FieldScreen::DoubleByteEditor::finish(int place) {
  if (has_only_pairs()) {
    // The positions between two characters accept no character.
    const std::vector<int> pairs = pairs_from(place);
    place = pairs.empty() ? size() : pairs.front();
  }
  screen_.finish_edit(place < size() ? positions_[place] : screen_.next_in_field(positions_.back()));
  return EditResult::Done;
}

EditResult FieldScreen::DoubleByteEditor::type(std::uint8_t code) {
  if (use_ == DoubleByteUse::Either && has_only_pairs() && cursor_ <= 1) {
    // The first character changes the field to one-byte characters.
    for (int place = 0; place < size(); ++place) {
      put(place, 0);
    }
    cursor_ = 0;
    refresh();
  }
  if (has_only_pairs()) {
    // The control codes also have a form with two bytes.
    return code < kSpace ? type_pair_only(code) : EditResult::WrongSet;
  }
  int place = cursor_;
  // The character goes after a Shift In, and not in its place.
  place += part(place) == CellPart::ShiftIn;
  if (place >= size()) {
    return EditResult::FieldFull;
  }
  const bool in_double = is_pair(place) && use_ != DoubleByteUse::Attribute;
  if (screen_.insert_mode() && !(part(place) == CellPart::Single && this->code(place) == 0)) {
    const bool splits = in_double && part(place - 1) != CellPart::ShiftOut;
    place -= in_double && !splits;
    if (!make_space(place, splits ? 3 : 1)) {
      return EditResult::FieldFull;
    }
    if (splits) {
      put(place++, kShiftIn);
      put(place + 1, kShiftOut);
    }
    put(place, code);
    return finish(place + 1);
  }
  if (in_double) {
    put(place++, kShiftIn);
    put(place, code);
    continue_single(place + 1);
  } else {
    const CellPart old = part(place);
    put(place, code);
    if (old == CellPart::ShiftOut) {
      continue_single(place + 1);
    } else if (old == CellPart::Left) {
      put(place + 1, 0);
    }
  }
  return finish(place + 1);
}

/// Type a character in a field that has only two-byte characters.
EditResult FieldScreen::DoubleByteEditor::type_pair_only(std::uint16_t code) {
  const std::vector<int> pairs = pairs_from(cursor_);
  if (pairs.empty()) {
    return EditResult::FieldFull;
  }
  if (screen_.insert_mode()) {
    auto empty = std::ranges::find_if(pairs, [this](int place) { return is_empty_pair(place); });
    if (empty == pairs.end()) {
      return EditResult::FieldFull;
    }
    for (; empty != pairs.begin(); --empty) {
      copy_pair(*empty, *std::prev(empty));
    }
  }
  put_pair(pairs.front(), code);
  return finish(pairs.front() + 2);
}

EditResult FieldScreen::DoubleByteEditor::type_double(std::uint16_t code) {
  if (use_ == DoubleByteUse::Either && !has_only_pairs()) {
    if (cursor_ != 0 || size() < 4) {
      return EditResult::WrongSet;
    }
    // The first character changes the field to two-byte characters.
    for (int place = 1; place < size() - 1; ++place) {
      put(place, 0);
    }
    put(0, kShiftOut);
    put(size() - 1, kShiftIn);
    refresh();
  }
  if (has_only_pairs()) {
    return type_pair_only(code);
  }
  int place = cursor_;
  const bool in_double = is_pair(place) || part(place) == CellPart::ShiftIn || part(place) == CellPart::ShiftOut;
  if (use_ == DoubleByteUse::None || (use_ == DoubleByteUse::Existing && !in_double)) {
    return EditResult::WrongSet;
  }
  const bool adds_shift = part(place) == CellPart::Single && use_ != DoubleByteUse::Attribute;
  const bool is_space = part(place) == CellPart::Single && this->code(place) == 0;
  place += part(place) == CellPart::ShiftOut;
  // An empty position does not need insert mode, but the positions after it
  // can have text.
  if (screen_.insert_mode() && !(is_space && !adds_shift && part(place + 1) == CellPart::Single && this->code(place + 1) == 0)) {
    if (!make_space(place, adds_shift ? 4 : 2)) {
      return EditResult::FieldFull;
    }
    if (adds_shift) {
      put(place++, kShiftOut);
      put(place + 2, kShiftIn);
    }
    put_pair(place, code);
    return finish(place + 2);
  }
  if (is_pair(place)) {
    put_pair(place, code);
    return finish(place + 2);
  }
  const int after = place + adds_shift + 2;
  if (after > size() || (after == size() && use_ != DoubleByteUse::Attribute)) {
    return EditResult::FieldFull;
  }
  if (adds_shift) {
    put(place++, kShiftOut);
  }
  put_pair(place, code);
  if (use_ != DoubleByteUse::Attribute) {
    continue_double(after);
  } else if (part(after) == CellPart::Right) {
    put(after, 0);
  }
  return finish(after);
}

void FieldScreen::DoubleByteEditor::erase() {
  const int place = cursor_;
  if (has_only_pairs()) {
    const std::vector<int> pairs = pairs_from(place);
    for (std::size_t i = 0; i + 1 < pairs.size(); ++i) {
      copy_pair(pairs[i], pairs[i + 1]);
    }
    if (!pairs.empty()) {
      put_pair(pairs.back(), 0);
    }
  } else {
    const CellPart here = part(place), after = part(place + 1);
    const bool shift = here == CellPart::ShiftOut || here == CellPart::ShiftIn;
    const bool is_empty = (here == CellPart::ShiftOut && after == CellPart::ShiftIn) ||
                          (here == CellPart::ShiftIn && after == CellPart::ShiftOut);
    if (shift && !is_empty) {
      return;
    }
    remove(place, shift || here == CellPart::Left ? 2 : 1);
  }
  screen_.set_modified(positions_[place], true);
  screen_.set_cursor(positions_[place]);
}

void FieldScreen::DoubleByteEditor::backspace() {
  if (cursor_ == 0) {
    return;
  }
  int place = cursor_ - 1;
  if (has_only_pairs()) {
    while (place >= 0 && !is_pair(place)) {
      --place;
    }
    if (place < 0) {
      return;
    }
  }
  // Go over a Shift In to the last character before it.
  if (part(place) == CellPart::ShiftIn && part(place - 1) == CellPart::Right) {
    --place;
  }
  place -= part(place) == CellPart::Right;
  cursor_ = place;
  screen_.set_cursor(positions_[place]);
  erase();
  // Remove Shift Out and Shift In if there is nothing between them.
  refresh();
  if (!has_only_pairs() && part(cursor_) == CellPart::ShiftIn && part(cursor_ - 1) == CellPart::ShiftOut) {
    --cursor_;
    erase();
  }
}

void FieldScreen::DoubleByteEditor::erase_to_end() {
  const bool only_pairs = has_only_pairs();
  const bool needs_shift_in = !only_pairs && use_ != DoubleByteUse::Attribute &&
                              (is_pair(cursor_) || part(cursor_) == CellPart::ShiftIn);
  for (int place = cursor_; place < size(); ++place) {
    if (!only_pairs || part(place) == CellPart::Left || part(place) == CellPart::Right) {
      put(place, 0);
    }
  }
  if (needs_shift_in) {
    put(cursor_, kShiftIn);
  }
  screen_.set_modified(positions_[cursor_], true);
  screen_.set_cursor(positions_[cursor_]);
}

int FieldScreen::DoubleByteEditor::word_length() const {
  int length = 0;
  bool in_space = false;
  const bool pairs = is_pair(cursor_);
  // The word ends where the type of the characters changes.
  for (int place = cursor_; place < size() && is_pair(place) == pairs && (pairs || part(place) == CellPart::Single);
       place += pairs ? 2 : 1) {
    const bool blank = code(place) <= kSpace;
    if (in_space && !blank) {
      return length;
    }
    in_space = in_space || blank;
    ++length;
  }
  return in_space && code(cursor_) <= kSpace ? 0 : length;
}

}  // namespace openpcomm
