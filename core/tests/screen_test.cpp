// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/screen.h"

#include <array>

#include "test.h"

using namespace openpcomm;

TEST(screen_colors) {
  std::array<std::uint32_t, kColorCount> palette{};
  palette[static_cast<std::size_t>(Color::Red)] = 0xf01818;
  CHECK_EQ(to_rgb(Color::Red, palette), 0xf01818u);
  // Black from the host is not the first color with a name.
  CHECK(rgb_color(0) != Color::Neutral);
  CHECK_EQ(to_rgb(rgb_color(0), palette), 0u);
  CHECK_EQ(to_rgb(rgb_color(0x123456), palette), 0x123456u);
}
