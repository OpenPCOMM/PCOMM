// SPDX-License-Identifier: AGPL-3.0-only
// The base class of each screen, and the cells that a view paints.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace openpcomm {

/// The colors of a cell. The first 16 are the 3270 colors X'F0' to X'FF'.
/// The next 4 are for a field that has no color from the host. A VT host can
/// also select a color with rgb_color().
enum class Color : std::uint32_t {
  Neutral, Blue, Red, Pink, Green, Turquoise, Yellow, White,
  Black, DeepBlue, Orange, Purple, PaleGreen, PaleTurquoise, Grey, BrightWhite,
  InputNormal, InputIntense, ProtectedNormal, ProtectedIntense,
};
inline constexpr int kColorCount = 20;

/// Return a color that is not in the list of names.
/// @param rgb  Red, green and blue as 0xRRGGBB.
constexpr Color rgb_color(std::uint32_t rgb) { return static_cast<Color>(0x1000000 | (rgb & 0xffffff)); }

/// Return a color as 0xRRGGBB.
/// @param color    The color.
/// @param palette  The values of the colors with names. It has kColorCount items.
constexpr std::uint32_t to_rgb(Color color, std::span<const std::uint32_t, kColorCount> palette) {
  const auto value = static_cast<std::uint32_t>(color);
  return value < kColorCount ? palette[value] : value & 0xffffff;
}

/// The color of the character in a cell, for a pixel of a CellPicture.
inline constexpr Color kInk = static_cast<Color>(0x2000000);
/// The background of a cell, for a pixel of a CellPicture.
inline constexpr Color kPaper = static_cast<Color>(0x2000001);

/// The size of the characters in a row. Two rows together show characters
/// with a double height. Each character with a double width uses two places,
/// thus only the first half of the cells in such a row shows.
enum class LineSize : std::uint8_t { Normal, DoubleWidth, DoubleTop, DoubleBottom };

/// A size in rows and columns.
struct ScreenSize {
  int rows = 24;
  int columns = 80;
  bool operator==(const ScreenSize&) const = default;
};

/// A rectangle of positions on a screen.
struct Block {
  int row = 0;
  int column = 0;
  int rows = 1;
  int columns = 1;

  /// Return the block between two corners. They can be in any order.
  static Block between(int row1, int column1, int row2, int column2);
  /// Return true if a position is in the block.
  bool contains(int at_row, int at_column) const {
    return at_row >= row && at_row < row + rows && at_column >= column && at_column < column + columns;
  }
  bool operator==(const Block&) const = default;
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
  bool strike = false;
  bool bold = false;
  bool italic = false;
  bool bitmap = false;  ///< True if the screen has a bitmap for the character.
  bool wide = false;    ///< True if the character also uses the next cell.
  LineSize line = LineSize::Normal;  ///< The same value in all cells of a row.
  bool attribute = false;  ///< True for the position of a field attribute.
  /// Not 0 if the screen has a picture for the cell. The number changes with
  /// the picture.
  std::uint32_t picture = 0;

  bool operator==(const DisplayCell&) const = default;
};

/// The pixels of one cell. They fill the cell, behind its character.
struct CellPicture {
  int columns = 0;
  int rows = 0;
  /// The pixels from the top left: a color, kInk or kPaper.
  std::vector<Color> pixels;

  CellPicture() = default;
  /// Make a picture that is empty.
  CellPicture(int new_columns, int new_rows)
      : columns(new_columns), rows(new_rows), pixels(static_cast<std::size_t>(new_columns) * new_rows, kPaper) {}
  /// Return one pixel.
  Color& at(int column, int row) { return pixels[static_cast<std::size_t>(row) * columns + column]; }
  Color at(int column, int row) const { return pixels[static_cast<std::size_t>(row) * columns + column]; }

  /// Return the pixels as 0xRRGGBB, from the top left.
  /// @param ink      The value for the color of the character.
  /// @param paper    The value for the background.
  /// @param palette  The values of the colors with names.
  std::vector<std::uint32_t> to_rgb(std::uint32_t ink, std::uint32_t paper,
                                    std::span<const std::uint32_t, kColorCount> palette) const;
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
  /// Return false if the host hides the cursor.
  virtual bool cursor_visible() const { return true; }
  /// Return the position of the cursor. Row 1, column 1 is position 0.
  int cursor() const { return cursor_; }
  /// Move the cursor.
  /// @param position  The new position. The function wraps it at the end.
  void set_cursor(int position) { cursor_ = wrap(position); }

  /// Return true if the view must show the screen like a mirror image. Column
  /// 1 is then at the right, for Arabic and Hebrew.
  bool right_to_left() const { return right_to_left_; }
  /// Select the direction of the screen.
  virtual void set_right_to_left(bool right_to_left) { right_to_left_ = right_to_left; }
  /// Return the place where the view shows a position, and the position of a
  /// place. The two are equal if the screen goes from left to right.
  int shown(int position) const {
    return right_to_left_ ? position - position % columns_ + columns_ - 1 - position % columns_ : position;
  }
  /// Return the block where the view shows a block of positions, and the
  /// other way.
  Block shown(Block block) const;
  /// Return the places where the view shows a group of cells.
  CellRun shown(CellRun run) const;
  /// Write all cells in the order in which a view shows them. The signs with a
  /// left and a right form, for example (, are also correct.
  /// @param cells  The output. It must have size() cells.
  void show(std::span<DisplayCell> cells) const;

  /// Write all cells for a view. The order is the one of the host.
  /// @param cells  The output. It must have size() cells.
  virtual void render(std::span<DisplayCell> cells) const = 0;

  /// Return the characters of all rows as text, in UTF-8. Each row ends with
  /// CR LF and has no spaces at its end. Hidden characters are spaces. The
  /// empty rows at the end are not in the text. Arabic and Hebrew words are in
  /// the order in which a person reads them.
  std::string text() const;
  /// Return the characters of a block as text, in UTF-8. CR LF is between
  /// two rows. The rows have no spaces at their end. Arabic and Hebrew words
  /// are in the order in which a person reads them.
  std::string text(const Block& block) const;
  /// Return the characters of each row of a block, in the order of the
  /// columns. Hidden characters are spaces.
  std::vector<std::u32string> characters(const Block& block) const;

  /// Return the picture of a cell. The cell must have one.
  /// @param position  The position of the cell.
  virtual CellPicture picture(int position) const {
    static_cast<void>(position);
    return {};
  }

  /// Return the pictures of cells side by side as one picture. Each cell must
  /// have one.
  /// @param position  The place of the cell at the left in a view.
  /// @param count     The number of cells, 1 or more.
  CellPicture pictures(int position, int count) const;

  /// Return the size of the bitmap of a character, in pixels.
  /// @return The size 0 if the screen has no bitmap for the character.
  virtual ScreenSize bitmap_size(char32_t character) const {
    static_cast<void>(character);
    return {0, 0};
  }
  /// Return one row of a bitmap. The pixel at the right is bit 0.
  /// @param character  The character. It must have a bitmap.
  /// @param row        The row, from 0.
  virtual std::uint32_t bitmap_row(char32_t character, int row) const {
    static_cast<void>(character);
    static_cast<void>(row);
    return 0;
  }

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
  bool right_to_left_ = false;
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
