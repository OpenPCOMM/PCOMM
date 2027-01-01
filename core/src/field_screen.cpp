// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/field_screen.h"

namespace openpcomm {

/// Return the field of the cursor if the user can type there. A screen
/// without fields is one large input field.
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

/// Return the last position that insert and delete can change. This is the
/// end of the field, or the end of the row on a screen without fields.
int FieldScreen::last_position() const {
  const auto field = field_at(cursor());
  if (!field) {
    return (cursor() / columns() + 1) * columns() - 1;
  }
  return wrap(field->start + field->length - 1);
}

EditResult FieldScreen::type(std::uint8_t code, bool numeric) {
  const auto field = input_field();
  if (!field) {
    return EditResult::ProtectedField;
  }
  if (field->is_numeric && !numeric) {
    return EditResult::NumericOnly;
  }
  if (insert_mode_ && code_at(cursor()) != 0) {
    // Move the characters right, into the first empty position.
    const int last = last_position();
    int empty = cursor();
    while (code_at(empty) != 0) {
      if (empty == last) {
        return EditResult::FieldFull;
      }
      empty = next(empty);
    }
    for (int to = empty; to != cursor(); to = previous(to)) {
      copy_cell(to, previous(to));
    }
  }
  put_code(cursor(), code);
  set_modified(cursor(), true);
  set_cursor(next(cursor()));
  skip_attributes();
  return EditResult::Done;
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
  if (!input_field()) {
    return EditResult::ProtectedField;
  }
  const int last = last_position();
  for (int to = cursor(); to != last; to = next(to)) {
    copy_cell(to, next(to));
  }
  put_code(last, 0);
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
  set_cursor(previous(cursor()));
  return delete_character();
}

EditResult FieldScreen::erase_to_end_of_field() {
  const auto field = input_field();
  if (!field) {
    return EditResult::ProtectedField;
  }
  const int end = wrap(field->start + field->length);
  int position = cursor();
  do {
    put_code(position, 0);
    position = next(position);
  } while (position != end);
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

void FieldScreen::back_tab() {
  // Start two positions back, thus the key also leaves the start of a field.
  int position = previous(cursor());
  if (is_attribute(position)) {
    position = previous(position);
  }
  for (int count = 0; count < size(); ++count, position = previous(position)) {
    if (is_attribute(position) && !is_attribute(next(position)) && !field_at(position)->is_protected) {
      set_cursor(next(position));
      return;
    }
  }
  set_cursor(0);
}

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
}

}  // namespace openpcomm
