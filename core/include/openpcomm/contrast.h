// SPDX-License-Identifier: AGPL-3.0-only
// Colors that a person can read: the contrast of WCAG 2.1. Each program uses it.
#pragma once

#include <cstdint>

#include "openpcomm/profile.h"

namespace openpcomm {

/// The smallest contrast of a text for persons who do not see well (WCAG 2.1,
/// success criterion 1.4.6).
inline constexpr double kHighContrast = 7.0;

/// Return the contrast of two colors: 1 for equal colors, and 21 for black
/// and white.
/// @param a  A color as 0xRRGGBB.
/// @param b  A different color.
double contrast_ratio(std::uint32_t a, std::uint32_t b);

/// Return a color that is as near as possible to a color, but easy to read.
/// @param color       The color of a text, as 0xRRGGBB.
/// @param background  The color behind the text.
/// @param minimum     The contrast that the text needs. If no color has it,
///                    the function returns black or white.
std::uint32_t readable_color(std::uint32_t color, std::uint32_t background, double minimum = kHighContrast);

/// Return colors with a high contrast for a session.
/// @param colors      The colors to change.
/// @param background  The new background.
/// @param text        The new color of a usual text.
Appearance::Colors high_contrast_colors(Appearance::Colors colors, std::uint32_t background, std::uint32_t text);

}  // namespace openpcomm
