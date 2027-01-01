// SPDX-License-Identifier: AGPL-3.0-only
#include "colors.h"

#include <algorithm>

namespace openpcomm::dos {

namespace {

// The usual colors of a PC.
constexpr Palette kPcColors = {0x000000, 0x0000aa, 0x00aa00, 0x00aaaa, 0xaa0000, 0xaa00aa, 0xaa5500, 0xaaaaaa,
                               0x555555, 0x5555ff, 0x55ff55, 0x55ffff, 0xff5555, 0xff55ff, 0xffff55, 0xffffff};

// The PC color for each host color, in the order of the type Color. No host
// color uses the numbers 4 and 8, which the menus need.
constexpr std::uint8_t kHostCodes[] = {0, 9, 12, 13, 10, 11, 14, 15, 0, 1, 6, 5, 2, 3, 7, 15};

/// Return the distance between two colors.
int distance(std::uint32_t a, std::uint32_t b) {
  int out = 0;
  for (int shift = 0; shift < 24; shift += 8) {
    const int difference = static_cast<int>(a >> shift & 0xff) - static_cast<int>(b >> shift & 0xff);
    out += difference * difference;
  }
  return out;
}

}  // namespace

ColorMap::ColorMap(const Appearance::Colors& colors) : codes_{}, palette_(kPcColors) {
  constexpr std::size_t kHostColors = std::size(kHostCodes);
  // From high to low, thus a color with a number that two colors use gets
  // the value of the usual one.
  for (std::size_t i = kHostColors; i-- > 0;) {
    codes_[i] = kHostCodes[i];
    palette_[kHostCodes[i]] = colors[i];
  }
  for (std::size_t i = kHostColors; i < codes_.size(); ++i) {
    codes_[i] = nearest(colors[i]);
  }
}

/// Return the number of the PC color that is the most similar.
/// @param color  The color as 0xRRGGBB.
std::uint8_t ColorMap::nearest(std::uint32_t color) const {
  const auto item = std::ranges::min_element(palette_, {}, [&](std::uint32_t other) { return distance(other, color); });
  return static_cast<std::uint8_t>(item - palette_.begin());
}

std::uint8_t ColorMap::attribute(const DisplayCell& cell) const {
  std::uint8_t foreground = code(cell.foreground), background = code(cell.background);
  if (cell.reverse) {
    std::swap(foreground, background);
  }
  return static_cast<std::uint8_t>(background << 4 | foreground);
}

}  // namespace openpcomm::dos
