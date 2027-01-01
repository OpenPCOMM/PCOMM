// SPDX-License-Identifier: AGPL-3.0-only
// The base class of each screen, and the cells that a view paints.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace openpcomm {

/// The colors of a cell. The first 16 are the 3270 colors X'F0' to X'FF'.
/// The next 4 are for a field that has no color from the host.
enum class Color : std::uint8_t {
  Neutral, Blue, Red, Pink, Green, Turquoise, Yellow, White,
  Black, DeepBlue, Orange, Purple, PaleGreen, PaleTurquoise, Grey, BrightWhite,
  InputNormal, InputIntense, ProtectedNormal, ProtectedIntense,
};
inline constexpr int kColorCount = 20;

/// A size in rows and columns.
struct ScreenSize {
  int rows = 24;
  int columns = 80;
  bool operator==(const ScreenSize&) const = default;
};

/// One cell, ready to paint.
struct DisplayCell {
  char32_t character = U' ';
  Color foreground = Color::Neutral;
  Color background = Color::Neutral;
  bool reverse = false;
  bool underline = false;
  bool blink = false;
  bool intense = false;
  bool separator = false;  ///< True for a vertical line between the columns.
  bool attribute = false;  ///< True for the position of a field attribute.

  bool operator==(const DisplayCell&) const = default;
};

/// A group of cells side by side in one row.
struct CellRun {
  int row = 0;
  int column = 0;
  int length = 0;

  bool operator==(const CellRun&) const = default;
};

/// A screen with rows, columns and a cursor.
class Screen {
 public:
  virtual ~Screen() = default;

  /// Return the number of rows.
  int rows() const { return rows_; }
  /// Return the number of columns.
  int columns() const { return columns_; }
  /// Return the number of positions.
  int size() const { return rows_ * columns_; }
  /// Return the number of rows and columns.
  ScreenSize screen_size() const { return {rows_, columns_}; }
  /// Return the position of the cursor. Row 1, column 1 is position 0.
  int cursor() const { return cursor_; }
  /// Move the cursor.
  /// @param position  The new position. The function wraps it at the end.
  void set_cursor(int position) { cursor_ = wrap(position); }

  /// Write all cells for a view.
  /// @param cells  The output. It must have size() cells.
  virtual void render(std::span<DisplayCell> cells) const = 0;

  /// Return the position after another one. The last position wraps to 0.
  int next(int position) const { return position + 1 == size() ? 0 : position + 1; }
  /// Return the position before another one. Position 0 wraps to the end.
  int previous(int position) const { return position == 0 ? size() - 1 : position - 1; }

 protected:
  /// @param rows     The number of rows.
  /// @param columns  The number of columns.
  Screen(int rows, int columns) : rows_(rows), columns_(columns) {}
  /// Change the size and move the cursor to position 0.
  void set_size(int rows, int columns) {
    rows_ = rows;
    columns_ = columns;
    cursor_ = 0;
  }
  /// Return a position that is in the screen.
  /// @param position  A position that can be before the start or after the end.
  int wrap(int position) const { return ((position % size()) + size()) % size(); }

 private:
  int rows_;
  int columns_;
  int cursor_ = 0;
};

/// Keeps a picture of a screen and finds the cells that changed. A view
/// then paints only these cells.
class ScreenImage {
 public:
  /// Take a new picture.
  /// @param screen  The screen.
  /// @return The groups of cells that are different from the last picture.
  ///         All rows, if the size of the screen changed.
  std::vector<CellRun> update(const Screen& screen);
  /// Forget the picture. The next update returns all rows.
  void clear() { cells_.clear(); }

  /// Return one cell of the last picture.
  const DisplayCell& at(int row, int column) const {
    return cells_[static_cast<std::size_t>(row) * columns_ + column];
  }
  /// Return the number of rows in the last picture.
  int rows() const { return columns_ == 0 ? 0 : static_cast<int>(cells_.size()) / columns_; }
  /// Return the number of columns in the last picture.
  int columns() const { return columns_; }

 private:
  int columns_ = 0;
  std::vector<DisplayCell> cells_;
  std::vector<DisplayCell> scratch_;
};

}  // namespace openpcomm
