// SPDX-License-Identifier: AGPL-3.0-only
// The formats are in the description of the 3179 G terminal (GA18-2261),
// chapter 3. The appendix "GDF order descriptions" of the GDDM Base
// Programming Reference (SC33-0332) gives the details of the shapes.
#include "openpcomm/graphics3270.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace openpcomm {

namespace {

constexpr int kCellWidth = LoadedSymbol::kWidth, kCellHeight = LoadedSymbol::kHeight;
/// The host cannot send more than this in structured fields that belong
/// together.
constexpr std::size_t kMaxPending = 4 * 1024 * 1024;

/// The order codes that have a function of their own.
enum Order : std::uint8_t {
  kNoOperation = 0x00,
  kSetPosition = 0x21,
  kEndPrologue = 0x3e,
  kEndArea = 0x60,
  kBeginArea = 0x68,
  kEndOfSymbol = 0xff,
  // These orders start at the current position. With the bit kAtPoint, they
  // start at the first point in their data.
  kLine = 0x81,
  kMarker = 0x82,
  kText = 0x83,
  kFillet = 0x85,
  kFullArc = 0x87,
  kBeginImage = 0x91,
  kImageData = 0x92,
  kEndImage = 0x93,
  kRelativeLine = 0xa1,
  kAtPoint = 0x40,
};

/// The commands in the structured fields.
enum Command : std::uint8_t { kBeginProcedure = 0x30, kBeginDataUnit = 0x40, kBeginSegment = 0x70 };

/// The instructions of a procedure.
enum Instruction : std::uint8_t {
  kAttachCursor = 0x08,
  kDetachCursor = 0x09,
  kErase = 0x0a,
  kStopDraw = 0x0f,
  kSetDefaults = 0x21,
  kSetCursor = 0x31,
};

/// Return true if an order has one byte of data and no length. The code
/// shows this.
bool has_one_byte(std::uint8_t code) { return (code & 0x88) == 0x08; }

/// Return a signed number of two bytes.
int signed16(ByteView data, std::size_t at) { return static_cast<std::int16_t>(read16(data, at)); }

/// Return the points in the data of an order.
std::vector<RasterPoint> points(ByteView data) {
  std::vector<RasterPoint> out;
  for (std::size_t at = 0; at + 4 <= data.size(); at += 4) {
    out.push_back({static_cast<double>(signed16(data, at)), static_cast<double>(signed16(data, at + 2))});
  }
  return out;
}

/// The lengths of the dashes and spaces for the line types 1 to 7.
std::span<const int> dashes(int line_type) {
  static constexpr int kDotted[] = {1, 3}, kShortDashes[] = {5, 4}, kDashDot[] = {9, 3, 1, 3},
                       kDoubleDots[] = {1, 2, 1, 6}, kLongDashes[] = {12, 5}, kDashDoubleDot[] = {9, 3, 1, 2, 1, 3};
  switch (line_type) {
    case 1: return kDotted;
    case 2: return kShortDashes;
    case 3: return kDashDot;
    case 4: return kDoubleDots;
    case 5: return kLongDashes;
    case 6: return kDashDoubleDot;
    default: return {};
  }
}
constexpr int kInvisibleLine = 8;

/// Make the tile of a pattern that the terminal has.
/// @param pattern  A number from 1 to 16.
RasterTile built_in_pattern(int pattern) {
  constexpr int kSize = 8;
  RasterTile out{kSize, kSize, std::vector<std::uint8_t>(kSize * kSize)};
  for (int y = 0; y < kSize; ++y) {
    for (int x = 0; x < kSize; ++x) {
      bool on = false;
      if (pattern <= 8) {
        // Put the pixels of each density as far apart as possible. The
        // order of the pixels has the bits of x^y and y from low to high.
        int rank = 0;
        for (int bit = 0; bit < 3; ++bit) {
          rank = rank << 2 | ((x ^ y) >> bit & 1) << 1 | (y >> bit & 1);
        }
        on = rank < kSize * kSize * (9 - pattern) / 9;
      } else {
        switch (pattern) {
          case 9: on = x % 4 == 0; break;
          case 10: on = y % 4 == 0; break;
          case 11: on = (x + y) % 8 == 0; break;
          case 12: on = (x + y) % 4 == 0; break;
          case 13: on = (x + 8 - y) % 8 == 0; break;
          case 14: on = (x + 8 - y) % 4 == 0; break;
          case 15: break;
          default: on = true; break;
        }
      }
      out.pixels[y * kSize + x] = on ? RasterTile::kInk : 0;
    }
  }
  return out;
}

/// The lines of a marker. 0,0 is its center, and it has 9 by 9 units.
struct MarkerShape {
  std::vector<std::vector<RasterPoint>> lines;
  bool is_filled = false;
};

/// Return the shape of a marker that the terminal has.
/// @param marker  A number from 1 to 10.
MarkerShape marker_shape(int marker) {
  const std::vector<RasterPoint> diamond{{0, 4}, {4, 0}, {0, -4}, {-4, 0}, {0, 4}};
  const std::vector<RasterPoint> square{{-3, 3}, {3, 3}, {3, -3}, {-3, -3}, {-3, 3}};
  switch (marker) {
    case 2: return {{{{-4, 0}, {4, 0}}, {{0, -4}, {0, 4}}}};
    case 3: return {{diamond}};
    case 4: return {{square}};
    case 5: return {{{{0, -4}, {0, 4}}, {{-4, 2}, {4, -2}}, {{-4, -2}, {4, 2}}}};
    case 6: return {{{{0, -4}, {0, 4}}, {{-4, 0}, {4, 0}}, {{-3, -3}, {3, 3}}, {{-3, 3}, {3, -3}}}};
    case 7: return {{diamond}, true};
    case 8: return {{square}, true};
    case 9: return {{{{0, 0}, {0, 0}}}};
    case 10: return {{{{-1, 2}, {1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}}}};
    default: return {{{{-4, -4}, {4, 4}}, {{-4, 4}, {4, -4}}}};
  }
}

// The graphics cursor is a cross.
constexpr int kCursorRadius = 7;
constexpr std::uint8_t kCursorColor = 7;

}  // namespace

// ---------------------------------------------------------------------------
// The attributes

/// An order that sets one attribute.
struct Graphics3270::OrderItem {
  std::uint8_t code;
  Item item;
};

/// An attribute in the instruction Set Current Defaults.
struct Graphics3270::DefaultItem {
  std::uint8_t set;
  int bit;  ///< The bit of the mask. Bit 0 is the highest one.
  Item item;
  int size;  ///< The number of bytes.
};

/// Set an attribute.
/// @param attributes  The attributes to change.
/// @param item        The attribute.
/// @param value       The data from the host. The value 0 is the default.
void Graphics3270::set(Attributes& attributes, Item item, ByteView value) const {
  const auto number = [&] { return value.empty() ? std::uint8_t{0} : value[0]; };
  const auto set_number = [&](std::uint8_t Attributes::*member) {
    attributes.*member = number() != 0 ? number() : defaults_.*member;
  };
  const auto set_point = [&](Point Attributes::*member) {
    const auto all = points(value);
    attributes.*member = all.empty() || (all[0].x == 0 && all[0].y == 0) ? defaults_.*member : all[0];
  };
  const auto set_color = [&](int color, bool keeps_colors) {
    if (color == 0) {
      attributes.color = defaults_.color;
      attributes.keeps_colors = defaults_.keeps_colors;
    } else if (color <= 8) {
      attributes.color = static_cast<std::uint8_t>(color & 7);  // 8 is the background.
      attributes.keeps_colors = keeps_colors;
    }
  };
  const auto set_arc = [&](int index) {
    if (value.size() >= 2) {
      attributes.arc[index] = signed16(value, 0);
    }
  };
  constexpr std::uint8_t kNeutral = 7;
  switch (item) {
    case Item::Color: set_color(number(), number() == kNeutral); break;
    case Item::ExtendedColor:
      if (value.size() >= 2 && (value[0] == 0 || value[0] == 0xff)) {
        set_color(value[1], value[0] == 0xff && value[1] == kNeutral);
      }
      break;
    case Item::Mix: set_number(&Attributes::mix); break;
    case Item::LineType: set_number(&Attributes::line_type); break;
    case Item::LineWidth: set_number(&Attributes::line_width); break;
    case Item::CharacterAngle: set_point(&Attributes::angle); break;
    case Item::CharacterCell:
      set_point(&Attributes::cell);
      if (value.size() >= 8) {
        attributes.cell.x += read16(value, 4) / 65536.0;
        attributes.cell.y += read16(value, 6) / 65536.0;
      }
      break;
    case Item::CharacterDirection: set_number(&Attributes::direction); break;
    case Item::CharacterPrecision: set_number(&Attributes::precision); break;
    case Item::CharacterSet: set_number(&Attributes::character_set); break;
    case Item::CharacterShear: set_point(&Attributes::shear); break;
    case Item::MarkerCell: set_point(&Attributes::marker_cell); break;
    case Item::MarkerPrecision: set_number(&Attributes::marker_precision); break;
    case Item::MarkerSet: set_number(&Attributes::marker_set); break;
    case Item::MarkerSymbol: set_number(&Attributes::marker); break;
    case Item::PatternSet: set_number(&Attributes::pattern_set); break;
    case Item::PatternSymbol: set_number(&Attributes::pattern); break;
    case Item::Arc:
      for (int i = 0; i < 4 && value.size() >= 8; ++i) {
        attributes.arc[i] = signed16(value, static_cast<std::size_t>(i) * 2);
      }
      break;
    case Item::ArcP: set_arc(0); break;
    case Item::ArcQ: set_arc(1); break;
    case Item::ArcR: set_arc(2); break;
    case Item::ArcS: set_arc(3); break;
    case Item::Ignored: break;
  }
}

/// Do the instruction Set Current Defaults.
/// @param data  The set, the mask, the flags and the values.
/// @return False if the data is not correct.
bool Graphics3270::set_defaults(ByteView data) {
  static constexpr DefaultItem kItems[] = {
      {0, 0, Item::ExtendedColor, 2},    {0, 2, Item::Mix, 1},
      {0, 3, Item::Ignored, 1},  // The mix of the background.
      {1, 0, Item::LineType, 1},         {1, 1, Item::LineWidth, 1},
      {2, 0, Item::CharacterAngle, 4},   {2, 1, Item::CharacterCell, 4},
      {2, 2, Item::CharacterDirection, 1}, {2, 3, Item::CharacterPrecision, 1},
      {2, 4, Item::CharacterSet, 1},     {2, 5, Item::CharacterShear, 4},
      {3, 1, Item::MarkerCell, 4},       {3, 3, Item::MarkerPrecision, 1},
      {3, 4, Item::MarkerSet, 1},        {3, 7, Item::MarkerSymbol, 1},
      {4, 4, Item::PatternSet, 1},       {4, 7, Item::PatternSymbol, 1},
      {11, 0, Item::ArcP, 2},            {11, 1, Item::ArcQ, 2},
      {11, 2, Item::ArcR, 2},            {11, 3, Item::ArcS, 2},
  };
  if (data.size() < 4) {
    return false;
  }
  const int mask = read16(data, 1);
  const bool has_values = (data[3] & 0x80) != 0;
  std::size_t at = 4;
  Attributes changed = defaults_;
  // The value 0 is the usual value of the terminal.
  defaults_ = standard_;
  bool ok = true;
  for (const DefaultItem& item : kItems) {
    if (item.set != data[0] || (mask >> (15 - item.bit) & 1) == 0) {
      continue;
    }
    const auto size = static_cast<std::size_t>(item.size);
    if (!has_values) {
      const Bytes zero(size);
      if (item.set == 11) {
        changed.arc[item.bit] = standard_.arc[item.bit];
      } else {
        set(changed, item.item, zero);
      }
    } else if (at + size <= data.size()) {
      set(changed, item.item, data.subspan(at, size));
      at += size;
    } else {
      ok = false;
      break;
    }
  }
  defaults_ = changed;
  return ok;
}

// ---------------------------------------------------------------------------
// The structured fields

Graphics3270::Graphics3270(int rows, int columns, const SymbolSets& symbols, const CodePage& codepage)
    : symbols_(symbols),
      codepage_(codepage),
      columns_(columns),
      raster_(rows, columns, kCellWidth, kCellHeight),
      shape_(raster_.width(), raster_.height()) {}

void Graphics3270::reset() {
  raster_.clear();
  defaults_ = now_ = standard_;
  position_ = {};
  area_.reset();
  image_.reset();
  pending_.clear();
  cursor_shown_ = false;
  cursor_ = {};
}

CommandResult Graphics3270::receive(FieldType type, ByteView data) {
  constexpr std::uint8_t kFirst = 0x80, kLast = 0x40, kModeBits = 0x30, kStoreOnly = 0x20;
  if (data.size() < 2 || data[1] != 0) {  // The type of the object is not graphics.
    return CommandResult::BadCommand;
  }
  if ((data[0] & kFirst) != 0) {
    pending_.clear();
  }
  append(pending_, data.subspan(2));
  if (pending_.size() > kMaxPending) {
    pending_.clear();
    return CommandResult::BadCommand;
  }
  if ((data[0] & kLast) == 0) {
    return CommandResult::Done;
  }
  const Bytes all = std::exchange(pending_, {});
  switch (type) {
    case FieldType::Picture:
      return (data[0] & kModeBits) == kStoreOnly ? CommandResult::BadCommand : run_segments(all);
    case FieldType::Control: return run_procedures(all);
    case FieldType::Data:
      // The host asks for the position of the graphics cursor. No public
      // manual describes the reply.
      return all.empty() || all[0] != kBeginDataUnit ? CommandResult::BadCommand : CommandResult::Done;
  }
  return CommandResult::BadCommand;
}

/// Do all segments of a picture.
CommandResult Graphics3270::run_segments(ByteView data) {
  constexpr std::size_t kHeader = 10;
  constexpr std::uint8_t kInvisible = 0x80, kAppend = 0x06;
  while (!data.empty()) {
    if (data.size() < kHeader || data[0] != kBeginSegment || data[1] < kHeader - 2) {
      return CommandResult::BadCommand;
    }
    const std::size_t start = data[1] + 2U, length = read16(data, 8);
    if (start + length > data.size()) {
      return CommandResult::BadCommand;
    }
    if ((data[7] & kAppend) != kAppend) {
      now_ = defaults_;
      position_ = {};
      area_.reset();
      image_.reset();
    }
    if ((data[6] & kInvisible) == 0 && !run_orders(data.subspan(start, length))) {
      return CommandResult::BadCommand;
    }
    data = data.subspan(start + length);
  }
  return CommandResult::Done;
}

/// Do all procedures of a control field.
CommandResult Graphics3270::run_procedures(ByteView data) {
  constexpr std::size_t kHeader = 10;
  while (!data.empty()) {
    if (data.size() < kHeader || data[0] != kBeginProcedure || data[1] < kHeader - 2) {
      return CommandResult::BadCommand;
    }
    const std::size_t start = data[1] + 2U, length = read16(data, 8);
    if (start + length > data.size() || !run_instructions(data.subspan(start, length))) {
      return CommandResult::BadCommand;
    }
    data = data.subspan(start + length);
  }
  return CommandResult::Done;
}

/// Do the instructions of one procedure.
/// @return False if the data is not correct.
bool Graphics3270::run_instructions(ByteView data) {
  while (!data.empty()) {
    const std::uint8_t code = data[0];
    if (code == kNoOperation) {
      data = data.subspan(1);
      continue;
    }
    const bool is_short = has_one_byte(code);
    if (data.size() < 2 || (!is_short && data.size() < data[1] + 2U)) {
      return false;
    }
    const ByteView values = is_short ? data.subspan(1, 1) : data.subspan(2, data[1]);
    switch (code) {
      case kErase: raster_.clear(); break;
      case kAttachCursor: cursor_shown_ = true; break;
      case kDetachCursor: cursor_shown_ = false; break;
      case kSetCursor: set_cursor(values); break;
      case kSetDefaults:
        if (!set_defaults(values)) {
          return false;
        }
        break;
      default: break;  // Stop Draw and Comment have no function.
    }
    data = data.subspan(is_short ? 2 : data[1] + 2U);
  }
  return true;
}

/// Do the instruction Set Graphic Cursor Position.
/// @param data  The mask, the source of the data and the coordinates.
void Graphics3270::set_cursor(ByteView data) {
  std::size_t at = 2;
  const auto read = [&](std::uint8_t bit, double& value) {
    if (!data.empty() && (data[0] & bit) != 0 && at + 2 <= data.size()) {
      value = signed16(data, at);
      at += 2;
    }
  };
  read(0x80, cursor_.x);
  read(0x40, cursor_.y);
}

/// Do the orders of one segment.
/// @return False if the data is not correct.
bool Graphics3270::run_orders(ByteView data) {
  static constexpr OrderItem kItems[] = {
      {0x08, Item::PatternSet},         {0x0a, Item::Color},           {0x0c, Item::Mix},
      {0x18, Item::LineType},           {0x19, Item::LineWidth},       {0x22, Item::Arc},
      {0x26, Item::ExtendedColor},      {0x28, Item::PatternSymbol},   {0x29, Item::MarkerSymbol},
      {0x33, Item::CharacterCell},      {0x34, Item::CharacterAngle},  {0x35, Item::CharacterShear},
      {0x37, Item::MarkerCell},         {0x38, Item::CharacterSet},    {0x39, Item::CharacterPrecision},
      {0x3a, Item::CharacterDirection}, {0x3b, Item::MarkerPrecision}, {0x3c, Item::MarkerSet},
  };
  while (!data.empty()) {
    const std::uint8_t code = data[0];
    if (code == kNoOperation || code == kEndOfSymbol) {
      data = data.subspan(1);
      continue;
    }
    const bool is_short = has_one_byte(code);
    if (data.size() < 2 || (!is_short && data.size() < data[1] + 2U)) {
      return false;
    }
    const ByteView values = is_short ? data.subspan(1, 1) : data.subspan(2, data[1]);
    const auto item = std::ranges::find(kItems, code, &OrderItem::code);
    if (item != std::end(kItems)) {
      set(now_, item->item, values);
    } else if (!draw_order(code, values)) {
      return false;
    }
    data = data.subspan(is_short ? 2 : data[1] + 2U);
  }
  return true;
}

// ---------------------------------------------------------------------------
// The shapes

/// Return the pixel for a point of the host.
RasterPoint Graphics3270::to_raster(Point point) const {
  return {point.x + raster_.width() / 2, raster_.height() / 2 - 1 - point.y};
}

/// Paint a shape with the color and the mix of the host.
void Graphics3270::paint(const Stencil& shape, const RasterTile& tile) {
  raster_.paint(shape, tile, now_.color, static_cast<RasterMix>(now_.mix));
}

/// Do an order that is not for one attribute.
/// @param code  The order code.
/// @param data  The data. The function ignores an order that it does not know.
/// @return False if the data is not correct.
bool Graphics3270::draw_order(std::uint8_t code, ByteView data) {
  if (code == kBeginArea) {
    area_.emplace(Area{(data[0] & 0x40) != 0, {}, Stencil(raster_.width(), raster_.height())});
    return true;
  }
  if (code == kEndArea) {
    end_area();
    return true;
  }
  if (code == kImageData) {
    if (image_) {
      append(image_->data, data);
    }
    return true;
  }
  if (code == kEndImage) {
    end_image();
    return true;
  }
  if (code == kSetPosition) {
    const auto place = points(data);
    position_ = place.empty() ? position_ : place[0];
    return true;
  }
  if (code < 0x80) {
    return true;
  }

  // The other orders draw at the current position or at a point.
  Point place = position_;
  if ((code & kAtPoint) != 0) {
    if (data.size() < 4) {
      return false;
    }
    place = points(data)[0];
    data = data.subspan(4);
  }
  switch (code & ~kAtPoint) {
    case kLine: {
      std::vector<Point> path = points(data);
      path.insert(path.begin(), place);
      position_ = path.back();
      draw_path(std::move(path));
      break;
    }
    case kRelativeLine: {
      std::vector<Point> path{place};
      for (std::size_t i = 0; i + 2 <= data.size(); i += 2) {
        path.push_back({path.back().x + static_cast<std::int8_t>(data[i]),
                        path.back().y + static_cast<std::int8_t>(data[i + 1])});
      }
      position_ = path.back();
      draw_path(std::move(path));
      break;
    }
    case kFillet: {
      std::vector<Point> lines = points(data);
      lines.insert(lines.begin(), place);
      position_ = lines.back();
      if (lines.size() > 2) {
        // Each curve goes from the center of a line to the center of the
        // next one. The corner between the lines pulls it.
        constexpr int kSteps = 16;
        std::vector<Point> curve{lines[0]};
        for (std::size_t i = 1; i + 1 < lines.size(); ++i) {
          const Point start = curve.back(), corner = lines[i], next = lines[i + 1];
          const Point end = i + 2 == lines.size() ? next : Point{(corner.x + next.x) / 2, (corner.y + next.y) / 2};
          for (int step = 1; step <= kSteps; ++step) {
            const double t = static_cast<double>(step) / kSteps, u = 1 - t;
            curve.push_back({u * u * start.x + 2 * u * t * corner.x + t * t * end.x,
                             u * u * start.y + 2 * u * t * corner.y + t * t * end.y});
          }
        }
        lines = std::move(curve);
      }
      draw_path(std::move(lines));
      break;
    }
    case kFullArc: {
      if (data.size() < 2) {
        return false;
      }
      const double scale = read16(data, 0) / 256.0;
      const auto [p, q, r, s] = now_.arc;
      const double size = scale * std::max({std::abs(p), std::abs(q), std::abs(r), std::abs(s)});
      const int steps = std::clamp(static_cast<int>(size), 16, 180);
      std::vector<Point> path;
      for (int i = 0; i <= steps; ++i) {
        const double angle = 2 * std::numbers::pi * (i % steps) / steps;
        const double x = std::cos(angle) * scale, y = std::sin(angle) * scale;
        path.push_back({place.x + p * x + r * y, place.y + s * x + q * y});
      }
      position_ = place;
      draw_path(std::move(path));
      break;
    }
    case kMarker: {
      draw_marker(place);
      for (const Point next : points(data)) {
        draw_marker(next);
        place = next;
      }
      position_ = place;
      break;
    }
    case kText: draw_text(place, data); break;
    case kBeginImage:
      if (data.size() < 6) {
        return false;
      }
      image_ = Image{place, read16(data, 2), read16(data, 4), {}};
      break;
    default: break;
  }
  return true;
}

/// Draw lines, or add them to the area.
/// @param path  The points in the units of the host.
void Graphics3270::draw_path(std::vector<Point> path) {
  for (Point& point : path) {
    point = to_raster(point);
  }
  const bool is_visible = now_.line_type != kInvisibleLine && (!area_ || area_->has_boundary);
  Stencil& stencil = area_ ? area_->boundary : shape_;
  if (!area_) {
    shape_.clear();
  }
  long long phase = 0;
  for (std::size_t i = 1; i < path.size() && is_visible; ++i) {
    stencil.line(path[i - 1], path[i], dashes(now_.line_type), phase);
  }
  if (!area_) {
    if (now_.line_width > 1) {
      shape_.thicken();
    }
    paint(shape_);
    return;
  }
  // A line that starts at the end of the one before continues the figure.
  auto& figures = area_->figures;
  const auto same = [](Point a, Point b) { return std::abs(a.x - b.x) < 0.5 && std::abs(a.y - b.y) < 0.5; };
  if (figures.empty() || !same(figures.back().back(), path.front())) {
    figures.push_back(std::move(path));
  } else {
    figures.back().insert(figures.back().end(), path.begin() + 1, path.end());
  }
}

/// Fill the area, then draw its boundary.
void Graphics3270::end_area() {
  if (!area_) {
    return;
  }
  Area area = *std::exchange(area_, std::nullopt);
  shape_.clear();
  shape_.fill(area.figures);
  if (area.has_boundary) {
    if (now_.line_width > 1) {
      area.boundary.thicken();
    }
    // A pixel of the boundary gets its color only one time.
    for (int y = 0; y < shape_.height(); ++y) {
      for (int x = area.boundary.row(y).first; x < area.boundary.row(y).end; ++x) {
        if (area.boundary.has(x, y)) {
          shape_.remove(x, y);
        }
      }
    }
  }
  paint(shape_, pattern_tile());
  paint(area.boundary);
}

/// Draw the image. Each row has complete bytes.
void Graphics3270::end_image() {
  if (!image_) {
    return;
  }
  const Image image = *std::exchange(image_, std::nullopt);
  // The place is the corner at the top left, and not the center of a pixel.
  const int left = static_cast<int>(image.place.x) + raster_.width() / 2;
  const int top = raster_.height() / 2 - static_cast<int>(image.place.y);
  // An image without a width has no pixels.
  const std::size_t row_size = std::max<std::size_t>(static_cast<std::size_t>(image.width + 7) / 8, 1);
  shape_.clear();
  for (std::size_t i = 0; i < image.data.size(); ++i) {
    const int y = static_cast<int>(i / row_size), x = static_cast<int>(i % row_size) * 8;
    if (y >= image.height) {
      break;
    }
    for (int bit = 0; bit < 8 && x + bit < image.width; ++bit) {
      if ((image.data[i] >> (7 - bit) & 1) != 0) {
        shape_.plot(left + x + bit, top + y);
      }
    }
  }
  paint(shape_);
}

/// Return the pixels of a symbol as a tile.
RasterTile Graphics3270::tile_of(const LoadedSymbol& symbol, bool has_colors) const {
  RasterTile out{kCellWidth, kCellHeight, {}};
  out.pixels.reserve(kCellWidth * kCellHeight);
  for (int y = 0; y < kCellHeight; ++y) {
    for (int x = 0; x < kCellWidth; ++x) {
      const int color = symbol.color_at(x, y);
      const bool keeps = has_colors && now_.keeps_colors;
      out.pixels.push_back(static_cast<std::uint8_t>(color == 0 || keeps ? color : RasterTile::kInk));
    }
  }
  return out;
}

/// Return the pattern for the areas.
RasterTile Graphics3270::pattern_tile() const {
  if (now_.pattern <= 16) {
    return built_in_pattern(now_.pattern);
  }
  const SymbolSets::Store* const store = symbols_.find(now_.pattern_set, true);
  const LoadedSymbol* const symbol = store != nullptr ? store->find(now_.pattern) : nullptr;
  // A symbol that the host did not load is a blank.
  return tile_of(symbol != nullptr ? *symbol : LoadedSymbol{}, store != nullptr && store->has_colors);
}

/// Draw a symbol of the host in its usual size.
/// @param left  The first pixel column.
/// @param top   The first pixel row.
void Graphics3270::draw_symbol(const SymbolSets::Store& store, std::uint8_t code, int left, int top) {
  const LoadedSymbol* const symbol = store.find(code);
  if (symbol == nullptr) {
    return;
  }
  // Paint the pixels of each color in one step.
  const RasterTile tile = tile_of(*symbol, store.has_colors);
  for (int color = 1; color <= 8; ++color) {
    const std::uint8_t wanted = color == 8 ? RasterTile::kInk : static_cast<std::uint8_t>(color);
    if (std::ranges::count(tile.pixels, wanted) == 0) {
      continue;
    }
    shape_.clear();
    for (int i = 0; i < kCellWidth * kCellHeight; ++i) {
      if (tile.pixels[i] == wanted) {
        shape_.plot(left + i % kCellWidth, top + i / kCellWidth);
      }
    }
    paint(shape_, {1, 1, {wanted}});
  }
}

/// Add a line of a character or a marker to the shape.
/// @param stroke  The points in the units of the character.
/// @param place   The pixel of unit 0,0.
/// @param right   The distance of one unit to the right, in pixels.
/// @param up      The distance of one unit up.
void Graphics3270::draw_stroke(const StrokeFont::Stroke& stroke, Point place, Point right, Point up) {
  const auto at = [&](Point unit) {
    return Point{place.x + unit.x * right.x + unit.y * up.x, place.y + unit.x * right.y + unit.y * up.y};
  };
  long long phase = 0;
  for (std::size_t i = 1; i < stroke.size(); ++i) {
    shape_.line(at(stroke[i - 1]), at(stroke[i]), {}, phase);
  }
}

/// Draw a character string.
/// @param place  The corner of the first character, in the units of the host.
/// @param text   The host codes.
void Graphics3270::draw_text(Point place, ByteView text) {
  constexpr std::uint8_t kCharacterPrecision = 2, kStrokePrecision = 3;
  enum Direction { kTopToBottom = 2, kRightToLeft = 3, kBottomToTop = 4 };
  const SymbolSets::Store* const store = symbols_.find(now_.character_set, true);
  const double length = std::max(std::hypot(now_.angle.x, now_.angle.y), 1e-9);
  // The directions along the baseline and up, with y down as in the raster.
  const Point along{now_.angle.x / length, -now_.angle.y / length}, above{along.y, -along.x};
  const bool uses_cell = now_.precision >= kCharacterPrecision;
  const Point cell = uses_cell ? now_.cell : Point{kCellWidth, kCellHeight};

  const int direction = now_.direction;
  double x = direction == kRightToLeft ? -cell.x : 0, y = direction == kTopToBottom ? -cell.y : 0;
  const Point start = to_raster(place);
  const bool is_scaled = now_.precision >= kStrokePrecision;
  const Point unit = is_scaled ? Point{cell.x / kCellWidth, cell.y / kCellHeight} : Point{1, 1};
  const Point right{along.x * unit.x, along.y * unit.x};
  const double lean = is_scaled && now_.shear.y != 0 ? now_.shear.x / now_.shear.y : 0;
  const Point up{(above.x + along.x * lean) * unit.y, (above.y + along.y * lean) * unit.y};
  for (const std::uint8_t code : text) {
    const Point corner{start.x + along.x * x + above.x * y, start.y + along.y * x + above.y * y};
    if (store != nullptr) {
      draw_symbol(*store, code, static_cast<int>(std::floor(corner.x + 0.5)),
                  static_cast<int>(std::floor(corner.y + 0.5)) - kCellHeight + 1);
    } else if (const char32_t character = codepage_.to_unicode(code); character > U' ') {
      shape_.clear();
      for (const StrokeFont::Stroke& stroke : StrokeFont::strokes(character)) {
        if (is_scaled) {
          draw_stroke(stroke, corner, right, up);
        } else {
          draw_stroke(stroke, corner, {1, 0}, {0, -1});
        }
      }
      paint(shape_);
    }
    switch (direction) {
      case kTopToBottom: y -= cell.y; break;
      case kRightToLeft: x -= cell.x; break;
      case kBottomToTop: y += cell.y; break;
      default: x += cell.x; break;
    }
  }
}

/// Draw the current marker.
/// @param place  The center in the units of the host.
void Graphics3270::draw_marker(Point place) {
  constexpr int kBuiltIn = 10, kStrokePrecision = 3, kUnits = 9;
  const Point center = to_raster(place);
  if (now_.marker > kBuiltIn) {
    if (const SymbolSets::Store* const store = symbols_.find(now_.marker_set, true)) {
      draw_symbol(*store, now_.marker, static_cast<int>(center.x) - kCellWidth / 2,
                  static_cast<int>(center.y) - kCellHeight / 2);
    }
    return;
  }
  const bool is_scaled = now_.marker_precision >= kStrokePrecision;
  const Point unit = is_scaled ? Point{now_.marker_cell.x / kUnits, now_.marker_cell.y / kUnits} : Point{1, 1};
  MarkerShape shape = marker_shape(now_.marker);
  shape_.clear();
  if (shape.is_filled) {
    std::vector<std::vector<Point>> figures = shape.lines;
    for (Point& point : figures[0]) {
      point = {center.x + point.x * unit.x, center.y - point.y * unit.y};
    }
    shape_.fill(figures);
  }
  for (const auto& line : shape.lines) {
    draw_stroke(line, center, {unit.x, 0}, {0, -unit.y});
  }
  paint(shape_);
}

// ---------------------------------------------------------------------------
// The picture for the view

std::uint32_t Graphics3270::version(int position) const {
  std::uint32_t out = raster_.version(position);
  if (cursor_shown_) {
    const Point center = to_raster(cursor_);
    const double left = position % columns_ * kCellWidth, top = position / columns_ * kCellHeight;
    if (center.x + kCursorRadius >= left && center.x - kCursorRadius < left + kCellWidth &&
        center.y + kCursorRadius >= top && center.y - kCursorRadius < top + kCellHeight) {
      // The cells under the cursor change with its position.
      constexpr std::uint32_t kFactor = 0x01000193;
      out = (out * kFactor ^ static_cast<std::uint32_t>(static_cast<int>(center.x) + 1)) * kFactor ^
            static_cast<std::uint32_t>(static_cast<int>(center.y) + 1);
      out |= 0x80000000;
    }
  }
  return out;
}

void Graphics3270::draw(int position, CellPicture& out) const {
  const int left = position % columns_ * kCellWidth, top = position / columns_ * kCellHeight;
  const Point center = to_raster(cursor_);
  for (int row = 0; row < kCellHeight; ++row) {
    for (int column = 0; column < kCellWidth; ++column) {
      const int x = left + column, y = top + row;
      int color = raster_.at(x, y);
      if (cursor_shown_) {
        const int dx = std::abs(x - static_cast<int>(center.x)), dy = std::abs(y - static_cast<int>(center.y));
        color = (dx == 0 && dy <= kCursorRadius) || (dy == 0 && dx <= kCursorRadius) ? kCursorColor ^ color : color;
      }
      if (color != 0) {
        out.at(column, row) = static_cast<Color>(color);
      }
    }
  }
}

}  // namespace openpcomm
