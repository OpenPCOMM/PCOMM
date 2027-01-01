// SPDX-License-Identifier: AGPL-3.0-only
// The vector graphics of a 3270 terminal: lines, areas, arcs, text, images
// and the graphics cursor.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "openpcomm/bytes.h"
#include "openpcomm/codepage.h"
#include "openpcomm/raster.h"
#include "openpcomm/screen.h"
#include "openpcomm/stroke_font.h"
#include "openpcomm/symbol_sets.h"
#include "openpcomm/tn3270e.h"

namespace openpcomm {

/// The picture behind the characters of a 3270 screen. The host draws it
/// with structured fields, for example from GDDM. Point 0,0 of the host is
/// the center of the screen, and y goes up.
class Graphics3270 {
 public:
  /// The structured fields, by the second byte of their type.
  enum class FieldType : std::uint8_t { Data = 0x0f, Picture = 0x10, Control = 0x11 };

  /// @param rows      The number of rows of the screen.
  /// @param columns   The number of columns.
  /// @param symbols   The symbols of the host, for text, markers and patterns.
  /// @param codepage  The host code page. The two objects must live longer
  ///                  than the graphics.
  Graphics3270(int rows, int columns, const SymbolSets& symbols, const CodePage& codepage);

  /// Do a structured field.
  /// @param type  The type.
  /// @param data  The data after the number of the partition.
  CommandResult receive(FieldType type, ByteView data);
  /// Remove the picture, and set all attributes to their initial values.
  void reset();

  /// Return a number that changes with the picture in a cell.
  /// @param position  The position of the cell on the screen.
  /// @return 0 if nothing is in the cell.
  std::uint32_t version(int position) const;
  /// Draw the picture of one cell.
  /// @param position  The position of the cell on the screen.
  /// @param out       The output. The function keeps the pixels where the
  ///                  picture has no color.
  void draw(int position, CellPicture& out) const;

  /// Return the colors of a pixel, for tests: 0 for none, or the sum of 1
  /// for blue, 2 for red and 4 for green.
  int color_at(int x, int y) const { return raster_.at(x, y); }
  /// Return the size of the picture in pixels.
  ScreenSize size() const { return {raster_.height(), raster_.width()}; }

 private:
  /// A point in the units of the host.
  using Point = RasterPoint;

  /// The attributes that the host can set one by one.
  enum class Item : std::uint8_t {
    Color, ExtendedColor, Mix, LineType, LineWidth,
    CharacterAngle, CharacterCell, CharacterDirection, CharacterPrecision, CharacterSet, CharacterShear,
    MarkerCell, MarkerPrecision, MarkerSet, MarkerSymbol, PatternSet, PatternSymbol,
    Arc, ArcP, ArcQ, ArcR, ArcS, Ignored,
  };

  /// The attributes of the next shapes. The initial values are the usual
  /// values of a terminal.
  struct Attributes {
    std::uint8_t color = 4;        ///< Green. The sum of blue, red and green.
    bool keeps_colors = false;     ///< True to use the colors in the symbols.
    std::uint8_t mix = static_cast<std::uint8_t>(RasterMix::Overpaint);
    std::uint8_t line_type = 7;    ///< A solid line.
    std::uint8_t line_width = 1;
    Point angle{1, 0};
    Point cell{StrokeFont::kWidth, StrokeFont::kHeight};
    std::uint8_t direction = 1;    ///< From left to right.
    std::uint8_t precision = 1;
    std::uint8_t character_set = 0;
    Point shear{0, 1};
    Point marker_cell{StrokeFont::kWidth, StrokeFont::kWidth};
    std::uint8_t marker_precision = 1;
    std::uint8_t marker_set = 0;
    std::uint8_t marker = 1;       ///< A cross.
    std::uint8_t pattern_set = 0;
    std::uint8_t pattern = 16;     ///< A solid area.
    std::array<double, 4> arc{1, 1, 0, 0};  ///< P, Q, R and S.
  };
  struct OrderItem;
  struct DefaultItem;
  class Reader;

  /// An area that is not complete.
  struct Area {
    bool has_boundary = false;
    std::vector<std::vector<Point>> figures;
    Stencil boundary;
  };
  /// An image that is not complete.
  struct Image {
    Point place;
    int width = 0;
    int height = 0;
    Bytes data;
  };

  CommandResult run_segments(ByteView data);
  CommandResult run_procedures(ByteView data);
  bool run_orders(ByteView data);
  bool run_instructions(ByteView data);
  bool set_defaults(ByteView data);
  void set_cursor(ByteView data);
  void set(Attributes& attributes, Item item, ByteView value) const;

  bool draw_order(std::uint8_t code, ByteView data);
  void draw_path(std::vector<Point> points);
  void draw_text(Point place, ByteView text);
  void draw_marker(Point place);
  void draw_symbol(const SymbolSets::Store& store, std::uint8_t code, int left, int top);
  void draw_stroke(const StrokeFont::Stroke& stroke, Point place, Point right, Point up);
  void end_area();
  void end_image();
  void paint(const Stencil& shape, const RasterTile& tile = {});

  Point to_raster(Point point) const;
  RasterTile tile_of(const LoadedSymbol& symbol, bool has_colors) const;
  RasterTile pattern_tile() const;

  const SymbolSets& symbols_;
  const CodePage& codepage_;
  int columns_;
  Raster raster_;
  Stencil shape_;
  Attributes standard_;  ///< The values after reset().
  Attributes defaults_;  ///< The values at the start of a segment.
  Attributes now_;
  Point position_;
  std::optional<Area> area_;
  std::optional<Image> image_;
  Bytes pending_;  ///< The data of structured fields that belong together.
  bool cursor_shown_ = false;
  Point cursor_;
};

}  // namespace openpcomm
