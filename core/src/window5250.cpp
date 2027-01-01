// SPDX-License-Identifier: AGPL-3.0-only
#include "window5250.h"

#include <algorithm>

#include "reader5250.h"

namespace openpcomm {

namespace {

constexpr std::uint8_t kRestrictCursor = 0x80, kPullDown = 0x40;
constexpr std::uint8_t kBorderStructure = 0x01, kTitleStructure = 0x10;
constexpr std::uint8_t kBlue = 0x3a;

/// One character of a border: the code for the host and the picture.
struct BorderPart {
  std::uint8_t code;
  Glyph5250 glyph;
};

/// The border characters, in the order of the structured field.
enum Part { kUpperLeft, kTop, kUpperRight, kLeft, kRight, kLowerLeft, kBottom, kLowerRight, kPartCount };

/// Draws one window.
class WindowPainter {
 public:
  WindowPainter(Screen5250& screen, const Window5250& window)
      : screen_(screen), window_(window), attribute_(screen.color() ? kBlue : ds5250::kNormal) {}

  /// Use the structure for the border.
  void read_border(ByteView minor) {
    constexpr std::uint8_t kUseCharacters = 0x80;
    constexpr std::size_t kFirstPart = 6;
    attribute_ = attribute_or(minor, 4, screen_.color(), attribute_);
    for (std::size_t i = 0; i < kPartCount; ++i) {
      const std::uint8_t code = optional_byte(minor, kFirstPart + i);
      if (code != 0 && optional_byte(minor, 3) & kUseCharacters) {
        parts_[i] = {code, Glyph5250::None};
      }
    }
  }

  /// Draw the border and clear the area.
  void draw() {
    const int last_column = window_.first_column() + window_.width + Window5250::kBorder - 1;
    for (int row = window_.row; row <= window_.row + window_.depth + 1; ++row) {
      // The last attribute of the border continues the colors on the right.
      const int end = row * screen_.columns() + last_column;
      const std::uint8_t after = screen_.attribute_before(end + 1);
      if (window_.pull_down && row == window_.row) {
        put(row, window_.column + 1, kUpperLeft);
        put(row, last_column - 1, kUpperRight);
        continue;
      }
      for (int column = std::max(window_.column, 0); column <= last_column; ++column) {
        screen_.cell(row * screen_.columns() + column) = {};
      }
      put_attribute(row, window_.column, attribute_);
      if (Cell5250* first = cell(row, window_.column)) {
        constexpr std::uint8_t kNormalExtended = 0x80;
        first->primary = kNormalExtended;
      }
      if (row == window_.row) {
        put_edge(row, kUpperLeft, kTop, kUpperRight);
      } else if (row == window_.row + window_.depth + 1) {
        put_edge(row, kLowerLeft, kBottom, kLowerRight);
      } else {
        put(row, window_.column + 1, kLeft);
        put_attribute(row, window_.column + 2, ds5250::kNormal);
        put_attribute(row, last_column - 2, attribute_);
        put(row, last_column - 1, kRight);
      }
      screen_.put_code(end, after);
    }
  }

  /// Write the title in the center of the top border.
  void draw_title(ByteView minor) {
    constexpr std::size_t kTextStart = 6;
    if (window_.pull_down || minor.size() <= kTextStart) {
      return;
    }
    const std::uint8_t attribute = optional_byte(minor, 4 + screen_.color());
    const bool colored = ds5250::is_attribute(attribute);
    const int space = window_.width + 2;
    ByteView text = minor.subspan(kTextStart);
    text = text.first(std::min<std::size_t>(text.size(), std::max(space - 2 * colored, 0)));
    const int used = static_cast<int>(text.size()) + 2 * colored;
    int column = window_.column + 2 + (space - used) / 2;
    if (colored) {
      put_attribute(window_.row, column++, attribute);
    }
    for (const std::uint8_t code : text) {
      screen_.put_code(window_.row * screen_.columns() + column++, code);
    }
    if (colored) {
      put_attribute(window_.row, column, attribute_);
    }
  }

 private:
  /// Return a cell, or nullptr for the column before the screen.
  Cell5250* cell(int row, int column) {
    return column < 0 ? nullptr : &screen_.cell(row * screen_.columns() + column);
  }
  void put_attribute(int row, int column, std::uint8_t attribute) {
    if (cell(row, column) != nullptr) {
      screen_.put_code(row * screen_.columns() + column, attribute);
    }
  }
  void put(int row, int column, Part part) {
    screen_.put_glyph(row * screen_.columns() + column, parts_[part].code, parts_[part].glyph);
  }
  /// Draw the top or the bottom of the border.
  void put_edge(int row, Part left, Part middle, Part right) {
    const int first = window_.column + 1, last = first + window_.width + 3;
    put(row, first, left);
    for (int column = first + 1; column < last; ++column) {
      put(row, column, middle);
    }
    put(row, last, right);
  }

  static constexpr std::uint8_t kPeriod = 0x4b, kColon = 0x7a;

  Screen5250& screen_;
  const Window5250& window_;
  std::uint8_t attribute_;
  BorderPart parts_[kPartCount] = {
      {kPeriod, Glyph5250::UpperLeft},  {kPeriod, Glyph5250::Horizontal}, {kPeriod, Glyph5250::UpperRight},
      {kColon, Glyph5250::Vertical},    {kColon, Glyph5250::Vertical},    {kColon, Glyph5250::LowerLeft},
      {kPeriod, Glyph5250::Horizontal}, {kColon, Glyph5250::LowerRight},
  };
};

}  // namespace

void create_window(Screen5250& screen, int address, ByteView field) {
  constexpr std::size_t kMajorLength = 9;
  require(field.size() >= kMajorLength, ds5250::sense::kBadFieldLength);
  Window5250 window;
  window.row = address < 0 ? 0 : address / screen.columns();
  window.column = address < 0 ? -1 : address % screen.columns();
  window.depth = field[7];
  window.width = field[8];
  window.restrict_cursor = field[4] & kRestrictCursor;
  window.pull_down = field[4] & kPullDown;
  require(window.depth > 0 && window.width > 0 && window.row + window.depth + 1 < screen.rows() &&
              window.first_column() + window.width + Window5250::kBorder <= screen.columns(),
          ds5250::sense::kBadFieldParameter);

  WindowPainter painter(screen, window);
  ByteView title;
  for (Reader5250 in(field.subspan(kMajorLength)); !in.at_end();) {
    const ByteView minor = in.minor_structure();
    if (minor[1] == kBorderStructure) {
      painter.read_border(minor);
    } else if (minor[1] == kTitleStructure) {
      title = minor;
    }
  }
  painter.draw();
  painter.draw_title(title);
  screen.windows().push_back(window);
}

void remove_window(Screen5250& screen, int address, ByteView field) {
  auto& windows = screen.windows();
  const bool pull_down = optional_byte(field, 5) & kPullDown;
  const int row = address < 0 ? 0 : address / screen.columns();
  const int column = address < 0 ? -1 : address % screen.columns();
  const auto found = std::find_if(windows.rbegin(), windows.rend(), [&](const Window5250& window) {
    return window.row == row && window.column == column && window.pull_down == pull_down;
  });
  if (found == windows.rend()) {
    return;
  }
  const bool was_last = found == windows.rbegin();
  windows.erase(std::next(found).base());
  if (was_last && !windows.empty()) {
    windows.back().restrict_cursor = false;
  }
}

}  // namespace openpcomm
