// SPDX-License-Identifier: AGPL-3.0-only
// The characters and colors of a text mode screen.
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace openpcomm::dos {

/// One character of the text mode: a code page 437 character, and an
/// attribute with the foreground in bits 0 to 3 and the background in bits
/// 4 to 7. It has the layout of the video memory.
struct TextCell {
  std::uint8_t character = ' ';
  std::uint8_t attribute = 0x07;
  bool operator==(const TextCell&) const = default;
};
static_assert(sizeof(TextCell) == 2);

/// A rectangle of cells.
struct Rect {
  int row = 0;
  int column = 0;
  int height = 0;
  int width = 0;

  /// Return true if a cell is in the rectangle.
  bool contains(int at_row, int at_column) const {
    return at_row >= row && at_row < row + height && at_column >= column && at_column < column + width;
  }
};

/// The attributes of the menus and dialogs.
namespace style {
inline constexpr std::uint8_t kDesktop = 0x17;
inline constexpr std::uint8_t kWindow = 0x70;
inline constexpr std::uint8_t kHotKey = 0x74;
inline constexpr std::uint8_t kDisabled = 0x78;
inline constexpr std::uint8_t kSelected = 0x1f;
inline constexpr std::uint8_t kInput = 0x30;
inline constexpr std::uint8_t kError = 0x74;
inline constexpr std::uint8_t kShadow = 0x08;
}  // namespace style

/// A picture of the screen. The functions ignore the parts that are not in
/// the picture.
class Surface {
 public:
  Surface(int rows, int columns) { resize(rows, columns); }
  /// Change the size and clear all cells.
  void resize(int rows, int columns);

  int rows() const { return rows_; }
  int columns() const { return columns_; }
  /// Return all cells, row after row.
  const std::vector<TextCell>& cells() const { return cells_; }
  /// Return one cell.
  const TextCell& at(int row, int column) const { return cells_[index(row, column)]; }

  /// Write one cell.
  void put(int row, int column, TextCell cell);
  /// Copy cells into one row.
  /// @param cells  The cells. They must be in the picture.
  void copy(int row, int column, std::span<const TextCell> cells) {
    std::ranges::copy(cells, cells_.begin() + static_cast<std::ptrdiff_t>(index(row, column)));
  }
  /// Fill a rectangle with one cell.
  void fill(const Rect& area, TextCell cell);
  /// Write text in code page 437.
  /// @param width  The largest number of characters, or -1 for no limit.
  void text(int row, int column, std::string_view text, std::uint8_t attribute, int width = -1);
  /// Write a label. The character after "&" gets the color of a hot key.
  void label(int row, int column, std::string_view text, std::uint8_t attribute, std::uint8_t hot_attribute);
  /// Draw an empty window with a frame, a title and a shadow.
  void window(const Rect& area, std::string_view title);

 private:
  std::size_t index(int row, int column) const { return static_cast<std::size_t>(row) * columns_ + column; }

  int rows_ = 0;
  int columns_ = 0;
  std::vector<TextCell> cells_;
};

/// Return the number of columns of a label, without the "&".
int label_width(std::string_view label);
/// Return the hot key of a label as a small letter, or 0 if it has none.
char label_key(std::string_view label);

}  // namespace openpcomm::dos
