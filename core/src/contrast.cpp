// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/contrast.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace openpcomm {

namespace {

/// Return one part of a color.
/// @param shift  16 for red, 8 for green and 0 for blue.
constexpr std::uint32_t part(std::uint32_t color, int shift) { return color >> shift & 0xff; }

/// Return the relative luminance of a color, from 0 to 1.
double luminance(std::uint32_t color) {
  // The view asks for each group of cells, thus keep the powers.
  static const std::array<double, 256> linear = [] {
    std::array<double, 256> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
      const double value = static_cast<double>(i) / 255;
      out[i] = value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    }
    return out;
  }();
  return 0.2126 * linear[part(color, 16)] + 0.7152 * linear[part(color, 8)] + 0.0722 * linear[part(color, 0)];
}

}  // namespace

double contrast_ratio(std::uint32_t a, std::uint32_t b) {
  const auto [dark, light] = std::minmax({luminance(a), luminance(b)});
  return (light + 0.05) / (dark + 0.05);
}

std::uint32_t readable_color(std::uint32_t color, std::uint32_t background, double minimum) {
  constexpr std::uint32_t kBlack = 0, kWhite = 0xffffff;
  constexpr std::uint32_t kSteps = 16;
  if (contrast_ratio(color, background) >= minimum) {
    return color;
  }
  const std::uint32_t end = contrast_ratio(kWhite, background) > contrast_ratio(kBlack, background) ? kWhite : kBlack;
  for (std::uint32_t step = 1; step < kSteps; ++step) {
    std::uint32_t mixed = 0;
    for (const int shift : {16, 8, 0}) {
      mixed |= (part(color, shift) * (kSteps - step) + part(end, shift) * step) / kSteps << shift;
    }
    if (contrast_ratio(mixed, background) >= minimum) {
      return mixed;
    }
  }
  return end;
}

Appearance::Colors high_contrast_colors(Appearance::Colors colors, std::uint32_t background, std::uint32_t text) {
  for (std::uint32_t& color : colors) {
    color = readable_color(color, background);
  }
  colors[static_cast<std::size_t>(Color::Neutral)] = background;
  colors[static_cast<std::size_t>(Color::White)] = text;
  return colors;
}

}  // namespace openpcomm
