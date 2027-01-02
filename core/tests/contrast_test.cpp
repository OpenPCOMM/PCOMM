// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/contrast.h"

#include <cstdint>

#include "test.h"

using namespace openpcomm;

// The values are from the definition of the contrast ratio in WCAG 2.1.
TEST(contrast_has_the_values_of_the_standard) {
  CHECK(contrast_ratio(0xffffff, 0x000000) > 20.99);
  CHECK(contrast_ratio(0x000000, 0xffffff) < 21.01);
  CHECK_EQ(contrast_ratio(0x123456, 0x123456), 1.0);
  // The usual example of a grey that is good on white: 4.54 to 1.
  const double grey = contrast_ratio(0x767676, 0xffffff);
  CHECK(grey > 4.53 && grey < 4.55);
}

TEST(contrast_changes_only_colors_that_need_it) {
  CHECK_EQ(readable_color(0xffff00, 0x000000), 0xffff00u);
  const std::uint32_t red = readable_color(0xf01818, 0x000000);
  CHECK(red != 0xf01818 && red != 0xffffff);
  CHECK(contrast_ratio(red, 0x000000) >= kHighContrast);
  // It is still red.
  CHECK((red >> 16 & 0xff) > (red & 0xff));
  // No color has so much contrast with grey.
  CHECK_EQ(readable_color(0xff0000, 0x767676, 20), 0x000000u);
}

TEST(contrast_is_good_for_all_colors_of_a_session) {
  for (const std::uint32_t background : {0x000000u, 0xffffffu, 0x202020u}) {
    const auto colors = high_contrast_colors(Appearance::default_colors(), background, 0xffffff & ~background);
    CHECK_EQ(colors[0], background);
    for (std::size_t i = 1; i < colors.size(); ++i) {
      CHECK(contrast_ratio(colors[i], background) >= kHighContrast);
    }
  }
}
