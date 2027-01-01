// SPDX-License-Identifier: AGPL-3.0-only
#include "surface.h"

#include <cctype>

namespace openpcomm::dos {

void Surface::resize(int rows, int columns) {
  rows_ = rows;
  columns_ = columns;
  cells_.assign(static_cast<std::size_t>(rows) * columns, TextCell{});
}

void Surface::put(int row, int column, TextCell cell) {
  if (Rect{0, 0, rows_, columns_}.contains(row, column)) {
    cells_[index(row, column)] = cell;
  }
}

void Surface::fill(const Rect& area, TextCell cell) {
  for (int row = area.row; row < area.row + area.height; ++row) {
    for (int column = area.column; column < area.column + area.width; ++column) {
      put(row, column, cell);
    }
  }
}

void Surface::text(int row, int column, std::string_view text, std::uint8_t attribute, int width) {
  if (width >= 0) {
    text = text.substr(0, static_cast<std::size_t>(width));
  }
  for (const char character : text) {
    put(row, column++, {static_cast<std::uint8_t>(character), attribute});
  }
}

void Surface::label(int row, int column, std::string_view text, std::uint8_t attribute, std::uint8_t hot_attribute) {
  bool hot = false;
  for (const char character : text) {
    if (character == '&' && !hot) {
      hot = true;
      continue;
    }
    put(row, column++, {static_cast<std::uint8_t>(character), hot ? hot_attribute : attribute});
    hot = false;
  }
}

void Surface::window(const Rect& area, std::string_view title) {
  // The double-line characters of code page 437.
  constexpr std::uint8_t kHorizontal = 0xcd, kVertical = 0xba;
  const int bottom = area.row + area.height - 1, right = area.column + area.width - 1;
  const auto put_frame = [this](int row, int column, std::uint8_t character) {
    put(row, column, {character, style::kWindow});
  };
  fill(area, {' ', style::kWindow});
  for (int column = area.column; column <= right; ++column) {
    put_frame(area.row, column, kHorizontal);
    put_frame(bottom, column, kHorizontal);
  }
  for (int row = area.row; row <= bottom; ++row) {
    put_frame(row, area.column, kVertical);
    put_frame(row, right, kVertical);
  }
  put_frame(area.row, area.column, 0xc9);
  put_frame(area.row, right, 0xbb);
  put_frame(bottom, area.column, 0xc8);
  put_frame(bottom, right, 0xbc);
  if (!title.empty()) {
    const int width = std::min<int>(static_cast<int>(title.size()), area.width - 4);
    const int column = area.column + (area.width - width) / 2;
    put_frame(area.row, column - 1, ' ');
    text(area.row, column, title, style::kWindow, width);
    put_frame(area.row, column + width, ' ');
  }
  // The shadow keeps the characters and makes them dark.
  const auto shade = [this](int row, int column) {
    if (Rect{0, 0, rows_, columns_}.contains(row, column)) {
      cells_[index(row, column)].attribute = style::kShadow;
    }
  };
  for (int row = area.row + 1; row <= bottom + 1; ++row) {
    shade(row, right + 1);
    shade(row, right + 2);
  }
  for (int column = area.column + 2; column <= right; ++column) {
    shade(bottom + 1, column);
  }
}

int label_width(std::string_view label) {
  return static_cast<int>(label.size() - static_cast<std::size_t>(std::ranges::count(label, '&')));
}

char label_key(std::string_view label) {
  const std::size_t mark = label.find('&');
  return mark + 1 < label.size() && mark != std::string_view::npos
             ? static_cast<char>(std::tolower(static_cast<unsigned char>(label[mark + 1])))
             : '\0';
}

}  // namespace openpcomm::dos
