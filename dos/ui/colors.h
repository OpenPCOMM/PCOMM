// SPDX-License-Identifier: AGPL-3.0-only
// The colors of a session in the 16 colors of the text mode.
#pragma once

#include <array>
#include <cstdint>

#include "openpcomm/profile.h"

namespace openpcomm::dos {

/// The 16 colors of the text mode, as 0xRRGGBB.
using Palette = std::array<std::uint32_t, 16>;

/// Selects one of the 16 colors for each color of a session. Each host color
/// uses the PC color that is the most similar, and the palette changes it to
/// the exact color of the profile. The menus use the same palette.
class ColorMap {
 public:
  /// @param colors  The colors of the profile.
  explicit ColorMap(const Appearance::Colors& colors = Appearance::default_colors());

  /// Return the number of the PC color. A color without a name uses the PC
  /// color that is the most similar.
  std::uint8_t code(Color color) const {
    const auto index = static_cast<std::size_t>(color);
    return index < codes_.size() ? codes_[index] : nearest(static_cast<std::uint32_t>(color) & 0xffffff);
  }
  /// Return the attribute for a cell.
  std::uint8_t attribute(const DisplayCell& cell) const;
  /// Return the palette for the display.
  const Palette& palette() const { return palette_; }

 private:
  std::uint8_t nearest(std::uint32_t color) const;

  std::array<std::uint8_t, kColorCount> codes_;
  Palette palette_;
};

}  // namespace openpcomm::dos
