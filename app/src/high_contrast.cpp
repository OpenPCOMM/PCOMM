// SPDX-License-Identifier: AGPL-3.0-only
#include "high_contrast.h"

namespace openpcomm {

bool high_contrast() {
#ifdef _WIN32
  HIGHCONTRAST value{};
  value.cbSize = sizeof value;
  return ::SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof value, &value, 0) != FALSE &&
         (value.dwFlags & HCF_HIGHCONTRASTON) != 0;
#else
  return false;
#endif
}

std::uint32_t system_color(int index) {
  const COLORREF color = ::GetSysColor(index);
  return static_cast<std::uint32_t>(GetRValue(color) << 16 | GetGValue(color) << 8 | GetBValue(color));
}

COLORREF mark_color() {
#ifdef _WIN32
  if (high_contrast()) {
    return ::GetSysColor(COLOR_HOTLIGHT);
  }
#endif
  return RGB(0, 0, 255);
}

}  // namespace openpcomm
