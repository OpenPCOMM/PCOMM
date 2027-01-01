// SPDX-License-Identifier: AGPL-3.0-only
// The pixels of the 3270 graphics, and the shapes that go into them.
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace openpcomm {

/// A point in pixels. Point 0,0 is the center of the pixel at the top left.
struct RasterPoint {
  double x = 0;
  double y = 0;
};

/// The pixels of one shape, before they get a color. A pixel is in the shape
/// one time, also if two lines of the shape go through it.
class Stencil {
 public:
  /// @param width   The number of pixels in a row.
  /// @param height  The number of rows.
  Stencil(int width, int height);

  int width() const { return width_; }
  int height() const { return static_cast<int>(rows_.size()); }

  /// Remove all pixels.
  void clear();
  /// Add one pixel. The function ignores a pixel that is not in the raster.
  void plot(int x, int y);
  /// Remove one pixel.
  void remove(int x, int y);
  /// Add a line with both end points.
  /// @param dashes  The lengths of the pixels and of the spaces, or an empty
  ///                list for a solid line.
  /// @param phase   The number of pixels from the start of the dashes. The
  ///                function adds the length of the line.
  void line(RasterPoint from, RasterPoint to, std::span<const int> dashes, long long& phase);
  /// Add the area in closed figures. A point is in the area if a line from it
  /// goes through the figures an odd number of times.
  void fill(std::span<const std::vector<RasterPoint>> figures);
  /// Make each pixel twice as wide and as high.
  void thicken();

  /// Return true if a pixel is in the shape.
  bool has(int x, int y) const { return pixels_[static_cast<std::size_t>(y) * width_ + x] != 0; }
  /// The part of a row that can have pixels. It ends before end.
  struct Row {
    int first = 0;
    int end = 0;
  };
  Row row(int y) const { return rows_[y]; }

 private:
  int width_;
  std::vector<std::uint8_t> pixels_;
  std::vector<Row> rows_;
};

/// A small picture that fills an area again and again.
struct RasterTile {
  /// The value of a pixel that gets the color of the shape.
  static constexpr std::uint8_t kInk = 0xff;

  int width = 1;
  int height = 1;
  /// The pixels from the top left: a color, 0 for none, or kInk.
  std::vector<std::uint8_t> pixels{kInk};
};

/// How a new color and the color of a pixel go together.
enum class RasterMix : std::uint8_t { Or = 1, Overpaint = 2, Underpaint = 3, ExclusiveOr = 4, LeaveAlone = 5 };

/// A picture with 8 colors: 0 for none, or the sum of 1 for blue, 2 for red
/// and 4 for green. It knows which character cells changed.
class Raster {
 public:
  /// @param rows         The number of character rows.
  /// @param columns      The number of characters in a row.
  /// @param cell_width   The number of pixels in the width of a character.
  /// @param cell_height  The number of pixels in the height of a character.
  Raster(int rows, int columns, int cell_width, int cell_height);

  int width() const { return width_; }
  int height() const { return static_cast<int>(pixels_.size()) / width_; }
  /// Return the color of a pixel.
  std::uint8_t at(int x, int y) const { return pixels_[static_cast<std::size_t>(y) * width_ + x]; }

  /// Remove the picture.
  void clear();
  /// Paint a shape.
  /// @param shape  The pixels. It has the same size as the raster.
  /// @param tile   The picture in the shape.
  /// @param color  The color for the pixels of the tile without a color.
  /// @param mix    How the colors go together.
  void paint(const Stencil& shape, const RasterTile& tile, std::uint8_t color, RasterMix mix);

  /// Return a number that changes when a character cell gets new pixels.
  /// @param position  The position of the cell, from 0.
  /// @return 0 if nothing is in the cell.
  std::uint32_t version(int position) const { return versions_[position]; }

 private:
  int width_;
  int cell_height_;
  int columns_;
  std::vector<std::uint8_t> pixels_;
  std::vector<std::uint16_t> column_of_;  ///< The character column of each pixel column.
  std::vector<std::uint32_t> versions_;
  std::uint32_t changes_ = 0;
};

}  // namespace openpcomm
