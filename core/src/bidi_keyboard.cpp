// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/bidi_keyboard.h"

#include <algorithm>

#include "openpcomm/bidi.h"
#include "openpcomm/codepage.h"
#include "openpcomm/field_screen.h"
#include "openpcomm/host_session.h"

namespace openpcomm {

namespace {

/// The codes of a text in the order of the columns.
struct Layout {
  Bytes codes;
  std::size_t cursor = 0;  ///< The column for the next character.
};

/// Find the codes for a text, and the place of the next character.
/// @param text           The text in the order of the keys.
/// @param right_to_left  The direction of the screen.
/// @return No value if the code page does not have all characters.
std::optional<Layout> lay_out(std::u32string_view text, const CodePage& page, bool right_to_left) {
  std::u32string shapes = shape_arabic(text);
  const std::size_t count = shapes.size();
  // Add one more character like the last letter or digit. Its column is the
  // place of the cursor, and the signs at the end stay with the word.
  const auto last = std::find_if(shapes.rbegin(), shapes.rend(),
                                 [](char32_t c) { return direction_of(c) != TextDirection::Neutral; });
  shapes.push_back(last == shapes.rend() ? U' ' : char32_t{*last});
  const std::vector<int> order = screen_order(shapes, right_to_left);
  std::u32string columns = change_order(shapes, right_to_left);
  Layout out;
  out.cursor = static_cast<std::size_t>(std::ranges::find(order, static_cast<int>(count)) - order.begin());
  columns.erase(out.cursor, 1);
  for (const char32_t character : columns) {
    const auto code = page.from_shape(character);
    if (!code) {
      return std::nullopt;
    }
    out.codes.push_back(*code);
  }
  return out;
}

}  // namespace

std::u32string screen_text(std::u32string_view text, const CodePage& page, bool right_to_left) {
  std::u32string out = change_order(shape_arabic(text), right_to_left);
  for (char32_t& character : out) {
    if (const auto code = page.from_shape(character)) {
      character = page.to_unicode(*code);
    }
  }
  return out;
}

bool BidiKeyboard::screen_reversed() const { return session_.screen().right_to_left(); }

/// Return true if the user types in the field of the cursor against the
/// direction of the screen.
bool BidiKeyboard::is_turned(const FieldScreen& screen) const {
  const auto field = screen.input_field();
  return screen.types_right_to_left() != (field && reversed_field_ == field->start);
}

/// End a change of the screen.
void BidiKeyboard::finish(FieldScreen& screen) {
  screen.straighten();
  session_.show_cursor(screen.cursor());
}

/// Put the cursor at the correct end of a field that it entered.
void BidiKeyboard::enter_field(FieldScreen& screen) {
  const auto field = screen.input_field();
  if (field && field->start == screen.cursor() && is_turned(screen) && screen.turn_field()) {
    // The cursor is now at the last column, which is the first one after the
    // field is straight.
    screen.set_cursor(field->start);
    finish(screen);
  }
}

void BidiKeyboard::type(FieldScreen& screen, char32_t character) {
  const auto field = screen.input_field();
  if (!field || field->start != reversed_field_) {
    reversed_field_.reset();
  }
  const bool turned = is_turned(screen) && screen.turn_field();
  type_letter(screen, character, screen_reversed() != turned);
  if (turned) {
    finish(screen);
  }
  if (const auto now = screen.input_field(); now && (!field || now->start != field->start)) {
    enter_field(screen);
  }
}

/// Return true if the cursor and the characters are where the last key left
/// them.
bool BidiKeyboard::is_at_text(const FieldScreen& screen) const {
  if (!text_ || screen.cursor() != text_->places.front() + static_cast<int>(text_->cursor)) {
    return false;
  }
  const Bytes codes = screen.codes();
  return std::equal(text_->codes.begin(), text_->codes.end(), codes.begin() + text_->places.front());
}

/// Write the codes of the text at its first places.
/// @param count  The number of places.
void BidiKeyboard::write(FieldScreen& screen, std::size_t count) const {
  for (std::size_t i = 0; i < count; ++i) {
    screen.overwrite(text_->places[i], text_->codes[i]);
  }
}

/// Add a character to the text at the cursor.
/// @param right_to_left  The direction of the field.
void BidiKeyboard::type_letter(FieldScreen& screen, char32_t letter, bool right_to_left) {
  if (!is_at_text(screen)) {
    text_.reset();
  }
  const auto field = screen.input_field();
  const TextDirection direction = direction_of(letter);
  const bool other = right_to_left ? direction == TextDirection::Left || direction == TextDirection::Number
                                   : direction == TextDirection::Right;
  const CodePage& page = screen.codepage();
  Text text = text_.value_or(Text{});
  text.letters.push_back(letter);
  const auto layout = lay_out(text.letters, page, right_to_left);
  if (!field || !layout || (!text_ && !other && !is_arabic(letter))) {
    // The usual function is correct, or it shows the error.
    text_.reset();
    session_.do_type(letter);
    return;
  }

  const Bytes old_codes = std::exchange(text.codes, layout->codes);
  const int old_cursor = screen.cursor();
  text.cursor = layout->cursor;
  const std::size_t old_size = text.places.size();
  text_ = std::move(text);
  write(screen, old_size);
  if (layout->codes.size() > old_size) {
    // The screen does its usual checks for the last place.
    const int place = old_size == 0 ? old_cursor : screen.next(text_->places.back());
    text_->places.push_back(place);
    screen.set_cursor(place);
    session_.do_type(page.to_unicode(layout->codes.back()));
    const Inhibit inhibit = session_.info().inhibit;
    if (inhibit != Inhibit::None && inhibit != Inhibit::Wait) {
      text_->codes = old_codes;
      write(screen, old_size);
      screen.set_cursor(old_cursor);
      session_.show_cursor(old_cursor);
      text_.reset();
      return;
    }
    const int after = screen.next(place);
    // At the end of a row or of a field, the next character is a new text.
    if (inhibit == Inhibit::Wait || screen.cursor() != after || after % screen.columns() == 0 || !screen.accepts(after)) {
      text_.reset();
      return;
    }
  }
  screen.set_cursor(text_->places.front() + static_cast<int>(text_->cursor));
  session_.show_cursor(screen.cursor());
}

/// Remove the last character of the text at the cursor.
/// @return False if the cursor is not at a text that the user types.
bool BidiKeyboard::remove_letter(FieldScreen& screen, bool right_to_left) {
  if (!is_at_text(screen)) {
    return false;
  }
  text_->letters.pop_back();
  const auto layout = lay_out(text_->letters, screen.codepage(), right_to_left);
  if (!layout) {
    return false;
  }
  const int first = text_->places.front();
  text_->codes = layout->codes;
  text_->cursor = layout->cursor;
  write(screen, layout->codes.size());
  if (layout->codes.size() < text_->places.size()) {
    screen.set_cursor(text_->places.back());
    text_->places.pop_back();
    session_.do_key(Key::Delete);
  }
  screen.set_cursor(first + static_cast<int>(layout->cursor));
  session_.show_cursor(screen.cursor());
  if (text_->places.empty()) {
    text_.reset();
  }
  return true;
}

void BidiKeyboard::key(FieldScreen& screen, Key key) {
  const auto field = screen.input_field();
  if (!field || field->start != reversed_field_) {
    reversed_field_.reset();
  }
  // The arrows go to the side that the user sees.
  if (screen_reversed()) {
    switch (key) {
      case Key::Left: key = Key::Right; break;
      case Key::Right: key = Key::Left; break;
      case Key::FastLeft: key = Key::FastRight; break;
      case Key::FastRight: key = Key::FastLeft; break;
      default: break;
    }
  }
  switch (key) {
    case Key::ScreenReverse:
      forget();
      session_.reverse_screen();
      return;
    case Key::FieldReverse:
      forget();
      if (field) {
        reversed_field_ = reversed_field_ ? std::nullopt : std::optional(field->start);
        screen.set_cursor(screen.opposite(*field, screen.cursor()));
        session_.show_cursor(screen.cursor());
      }
      return;
    case Key::Backspace:
    case Key::Delete:
    case Key::DeleteWord:
    case Key::EraseEndOfField:
    case Key::EndOfField:
    case Key::FieldExit:
    case Key::FieldPlus:
    case Key::FieldMinus: {
      const bool turned = is_turned(screen) && screen.turn_field();
      if (key != Key::Backspace || !remove_letter(screen, screen_reversed() != turned)) {
        forget();
        session_.do_key(key);
      }
      if (turned) {
        finish(screen);
      }
      break;
    }
    default:
      forget();
      session_.do_key(key);
      break;
  }
  const bool arrow = key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down ||
                     key == Key::FastLeft || key == Key::FastRight || key == Key::FastUp || key == Key::FastDown;
  if (const auto now = screen.input_field(); now && !arrow && (!field || now->start != field->start)) {
    enter_field(screen);
  }
}

}  // namespace openpcomm
