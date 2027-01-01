// SPDX-License-Identifier: AGPL-3.0-only
// Selects a text mode of the display adapter.
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>

namespace openpcomm::dos {

/// One text mode.
struct TextMode {
  int rows;
  int columns;
  std::uint16_t number;  ///< The BIOS mode, or the VESA mode from 100h.
  std::uint8_t font;     ///< The BIOS function that loads a smaller font, or 0.
};

/// Return the smallest mode that shows a complete screen. If there is none,
/// return the mode that shows the largest part.
/// @param modes    The modes of the display. The list must not be empty.
/// @param rows     The number of rows of the screen.
/// @param columns  The number of columns of the screen.
inline const TextMode& best_mode(std::span<const TextMode> modes, int rows, int columns) {
  const auto rank = [&](const TextMode& mode) {
    const int visible = std::min(mode.rows, rows) * std::min(mode.columns, columns);
    return std::pair(-visible, mode.rows * mode.columns);
  };
  return *std::ranges::min_element(modes, {}, rank);
}

}  // namespace openpcomm::dos
