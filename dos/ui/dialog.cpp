// SPDX-License-Identifier: AGPL-3.0-only
#include "dialog.h"

#include <algorithm>
#include <cctype>

namespace openpcomm::dos {

namespace {

/// Return the attribute of a value.
std::uint8_t value_attribute(bool focused) { return focused ? style::kSelected : style::kInput; }

}  // namespace

// ---------------------------------------------------------------------------
// The fields

TextField::TextField(std::string label, std::string& value, int width, bool hidden, std::size_t maximum)
    : Field(std::move(label)), value_(value), width_(width), hidden_(hidden), maximum_(maximum),
      cursor_(value.size()) {}

std::optional<int> TextField::draw(Surface& surface, int row, int column, bool focused) const {
  const std::uint8_t attribute = value_attribute(focused);
  // The cursor is always visible, also if the value is longer than the field.
  const std::size_t last = static_cast<std::size_t>(width_ - 1);
  const std::size_t first = cursor_ > last ? cursor_ - last : 0;
  surface.fill({row, column, 1, width_}, {' ', attribute});
  surface.text(row, column, hidden_ ? std::string(value_.size() - first, '*') : value_.substr(first), attribute,
               width_);
  return column + static_cast<int>(cursor_ - first);
}

bool TextField::handle(const KeyPress& key) {
  switch (key.scan) {
    case scan::kLeft: cursor_ -= cursor_ > 0 ? 1 : 0; return true;
    case scan::kRight: cursor_ += cursor_ < value_.size() ? 1 : 0; return true;
    case scan::kHome: cursor_ = 0; return true;
    case scan::kEnd: cursor_ = value_.size(); return true;
    case scan::kBackspace:
      if (cursor_ > 0) {
        value_.erase(--cursor_, 1);
      }
      return true;
    case scan::kDelete:
      if (cursor_ < value_.size()) {
        value_.erase(cursor_, 1);
      }
      return true;
    default: break;
  }
  if (!key.is_text()) {
    return false;
  }
  if (value_.size() < maximum_) {
    value_.insert(cursor_++, 1, static_cast<char>(key.character));
  }
  return true;
}

ChoiceField::ChoiceField(std::string label, int& index, std::vector<std::string> choices)
    : Field(std::move(label)), index_(index), choices_(std::move(choices)) {
  for (const std::string& choice : choices_) {
    width_ = std::max(width_, static_cast<int>(choice.size()));
  }
}

std::optional<int> ChoiceField::draw(Surface& surface, int row, int column, bool focused) const {
  const std::uint8_t attribute = value_attribute(focused);
  surface.fill({row, column, 1, width()}, {' ', attribute});
  surface.put(row, column, {0x11, attribute});
  surface.text(row, column + 2, choices_[index_], attribute);
  surface.put(row, column + width() - 1, {0x10, attribute});
  return std::nullopt;
}

/// Select a different value.
void ChoiceField::step(int count) {
  const int size = static_cast<int>(choices_.size());
  index_ = (index_ + count + size) % size;
}

bool ChoiceField::handle(const KeyPress& key) {
  if (key.scan == scan::kLeft) {
    step(-1);
  } else if (key.scan == scan::kRight || key.character == ' ') {
    step(1);
  } else if (key.is_text()) {
    // Find the next value that starts with the character.
    for (std::size_t i = 0; i < choices_.size(); ++i) {
      step(1);
      if (!choices_[index_].empty() &&
          std::tolower(static_cast<unsigned char>(choices_[index_][0])) == std::tolower(key.character)) {
        break;
      }
    }
  } else {
    return false;
  }
  return true;
}

std::optional<int> CheckField::draw(Surface& surface, int row, int column, bool focused) const {
  surface.text(row, column, value_ ? "[x]" : "[ ]", value_attribute(focused));
  return column + 1;
}

bool CheckField::handle(const KeyPress& key) {
  if (key.character != ' ') {
    return false;
  }
  click();
  return true;
}

// ---------------------------------------------------------------------------
// Dialog

Dialog::Dialog(std::string title, std::vector<std::string> text) : title_(std::move(title)), text_(std::move(text)) {}

Dialog& Dialog::button(std::string label, Action action, Check check) {
  buttons_.push_back({std::move(label), std::move(action), std::move(check)});
  return *this;
}

std::unique_ptr<Dialog> Dialog::message(std::string title, std::vector<std::string> text) {
  auto out = std::make_unique<Dialog>(std::move(title), std::move(text));
  out->button("&OK");
  return out;
}

/// Return the row of a field. A blank row is between the text and the fields.
int Dialog::field_row(std::size_t field) const {
  const int text = static_cast<int>(text_.size());
  return area_.row + 2 + text + (text > 0 && !fields_.empty() ? 1 : 0) + static_cast<int>(field);
}

/// Return the column of a button.
int Dialog::button_column(std::size_t button) const {
  int total = -2, before = 0;
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    const int width = label_width(buttons_[i].label) + 4;
    total += width + 2;
    before += i < button ? width + 2 : 0;
  }
  return area_.column + (area_.width - total) / 2 + before;
}

std::optional<Cursor> Dialog::draw(Surface& surface) {
  std::size_t label = 0, width = std::max<std::size_t>(title_.size(), 30);
  int value = 0;
  for (const auto& field : fields_) {
    label = std::max(label, field->label().size());
    value = std::max(value, field->width());
  }
  for (const std::string& line : text_) {
    width = std::max(width, line.size());
  }
  width = std::max({width, label + 2 + value, error_.size()});
  area_ = Rect{};
  const int height = field_row(fields_.size()) + 4;
  area_ = center(surface, height, std::min(static_cast<int>(width) + 6, surface.columns()));
  value_column_ = area_.column + 3 + static_cast<int>(label) + 2;

  surface.window(area_, title_);
  for (std::size_t i = 0; i < text_.size(); ++i) {
    surface.text(area_.row + 2 + static_cast<int>(i), area_.column + 3, text_[i], style::kWindow, area_.width - 4);
  }
  std::optional<Cursor> cursor;
  for (std::size_t i = 0; i < fields_.size(); ++i) {
    const int row = field_row(i);
    surface.text(row, area_.column + 3, fields_[i]->label(), style::kWindow);
    const auto column = fields_[i]->draw(surface, row, value_column_, i == focus_);
    if (i == focus_ && column) {
      cursor = Cursor{row, *column};
    }
  }
  const int bottom = area_.row + area_.height - 1;
  surface.text(bottom - 3, area_.column + 3, error_, style::kError, area_.width - 4);
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    // Enter does the first button while a field has the focus.
    const bool is_default = on_button() ? focus_ - fields_.size() == i : i == 0;
    const std::uint8_t attribute = is_default ? style::kSelected : style::kInput;
    const int column = button_column(i);
    surface.fill({bottom - 2, column, 1, label_width(buttons_[i].label) + 4}, {' ', attribute});
    surface.label(bottom - 2, column + 2, buttons_[i].label, attribute, attribute);
  }
  return cursor;
}

/// Move to a different field or button.
void Dialog::move_focus(int step) {
  const int count = static_cast<int>(fields_.size() + buttons_.size());
  focus_ = static_cast<std::size_t>((static_cast<int>(focus_) + step + count) % count);
}

/// Do the function of a button, if the values are correct.
void Dialog::press(std::size_t button) {
  const Button& item = buttons_[button];
  error_ = item.check ? item.check() : "";
  if (error_.empty()) {
    // The action keeps the data, because the dialog ends first.
    close([action = item.action, data = data_] {
      if (action) {
        action();
      }
    });
  }
}

void Dialog::handle(const Event& event) {
  if (const auto* key = std::get_if<KeyPress>(&event)) {
    handle_key(*key);
  } else if (const auto* mouse = std::get_if<MouseInput>(&event)) {
    handle_mouse(*mouse);
  }
}

void Dialog::handle_key(const KeyPress& key) {
  if (key.scan == scan::kEscape) {
    close();
    return;
  }
  if (key.character == '\r') {
    press(on_button() ? focus_ - fields_.size() : 0);
    return;
  }
  if (!on_button() && fields_[focus_]->handle(key)) {
    return;
  }
  switch (key.scan) {
    case scan::kTab: move_focus(key.modifiers.shift ? -1 : 1); return;
    case scan::kUp:
    case scan::kLeft: move_focus(-1); return;
    case scan::kDown:
    case scan::kRight: move_focus(1); return;
    default: break;
  }
  if (!on_button()) {
    return;
  }
  if (key.character == ' ') {
    press(focus_ - fields_.size());
    return;
  }
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    if (key.character != 0 && label_key(buttons_[i].label) == std::tolower(key.character)) {
      press(i);
      return;
    }
  }
}

void Dialog::handle_mouse(const MouseInput& mouse) {
  if (mouse.button != MouseEvent::Button::Left || mouse.action == MouseEvent::Action::Release) {
    return;
  }
  for (std::size_t i = 0; i < fields_.size(); ++i) {
    if (mouse.row == field_row(i) && area_.contains(mouse.row, mouse.column)) {
      focus_ = i;
      if (mouse.column >= value_column_ && mouse.column < value_column_ + fields_[i]->width()) {
        fields_[i]->click();
      }
    }
  }
  for (std::size_t i = 0; i < buttons_.size(); ++i) {
    if (Rect{area_.row + area_.height - 3, button_column(i), 1, label_width(buttons_[i].label) + 4}.contains(
            mouse.row, mouse.column)) {
      focus_ = fields_.size() + i;
      press(i);
      return;
    }
  }
}

std::vector<std::string> wrap_text(const std::string& text, std::size_t width) {
  std::vector<std::string> out;
  for (std::size_t start = 0; start < text.size();) {
    std::size_t end = text.size();
    if (end - start > width) {
      const std::size_t space = text.rfind(' ', start + width);
      end = space == std::string::npos || space <= start ? start + width : space;
    }
    out.push_back(text.substr(start, end - start));
    start = end < text.size() && text[end] == ' ' ? end + 1 : end;
  }
  return out;
}

}  // namespace openpcomm::dos
