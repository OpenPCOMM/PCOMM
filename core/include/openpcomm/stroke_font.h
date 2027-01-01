// SPDX-License-Identifier: AGPL-3.0-only
// Characters that are made of lines. They can have each size and angle.
#pragma once

#include <vector>

#include "openpcomm/raster.h"

namespace openpcomm {

/// The characters in the 3270 graphics. Each one has a cell of 9 by 16
/// units. Unit 0,0 is at the bottom left.
class StrokeFont {
 public:
  static constexpr int kWidth = 9, kHeight = 16;

  /// A list of points that lines join.
  using Stroke = std::vector<RasterPoint>;

  /// Return the lines of a character.
  /// @param character  The character. The font has the characters of Latin-1.
  ///                   For others, the lines are an empty box.
  static std::vector<Stroke> strokes(char32_t character);
};

}  // namespace openpcomm
