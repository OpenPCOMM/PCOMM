// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/screen_text.h"

#include <algorithm>

namespace openpcomm {

ScreenText::ScreenText(int rows, int columns) : Screen(rows, columns), characters_(size(), ' ') {}

void ScreenText::clear() {
  std::ranges::fill(characters_, ' ');
  set_cursor(0);
  parse_ = Parse::Text;
  wrap_pending_ = false;
}

/// Move the cursor down. In the last row, move the screen up.
void ScreenText::line_feed() {
  if (cursor() + columns() < size()) {
    set_cursor(cursor() + columns());
    return;
  }
  std::shift_left(characters_.begin(), characters_.end(), columns());
  std::fill(characters_.end() - columns(), characters_.end(), ' ');
}

/// Show one character, or do one control code.
void ScreenText::put(std::uint8_t byte) {
  const int column = cursor() % columns();
  const int row_start = cursor() - column;
  switch (byte) {
    case '\r': set_cursor(row_start); break;
    case '\n': line_feed(); break;
    case '\b': set_cursor(row_start + std::max(column - 1, 0)); break;
    case '\t': set_cursor(row_start + std::min((column / 8 + 1) * 8, columns() - 1)); break;
    default:
      if (byte < ' ' || byte == 0x7f) {
        return;
      }
      if (wrap_pending_) {
        set_cursor(row_start);
        line_feed();
      }
      characters_[cursor()] = byte;
      // The cursor stays in the last column until the next character.
      wrap_pending_ = cursor() % columns() == columns() - 1;
      if (!wrap_pending_) {
        set_cursor(cursor() + 1);
      }
      return;
  }
  wrap_pending_ = false;
}

void ScreenText::write(ByteView text) {
  constexpr std::uint8_t kEscape = 0x1b;
  for (const std::uint8_t byte : text) {
    switch (parse_) {
      case Parse::Text:
        if (byte == kEscape) {
          parse_ = Parse::Escape;
        } else {
          put(byte);
        }
        break;
      case Parse::Escape: parse_ = byte == '[' ? Parse::Sequence : Parse::Text; break;
      case Parse::Sequence:
        if (byte >= 0x40 && byte <= 0x7e) {
          parse_ = Parse::Text;
        }
        break;
    }
  }
}

void ScreenText::render(std::span<DisplayCell> cells) const {
  for (int i = 0; i < size(); ++i) {
    cells[i] = DisplayCell{};
    cells[i].character = characters_[i];
    cells[i].foreground = Color::InputNormal;
  }
}

}  // namespace openpcomm
