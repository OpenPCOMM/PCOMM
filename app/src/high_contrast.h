// SPDX-License-Identifier: AGPL-3.0-only
// The high-contrast colors of Windows.
#pragma once

#include <afxwin.h>

#include <cstdint>

namespace openpcomm {

/// Return true if the user selected a high contrast in Windows.
bool high_contrast();

/// Return a color of Windows as 0xRRGGBB.
/// @param index  A number of GetSysColor(), for example COLOR_WINDOW.
std::uint32_t system_color(int index);

/// Return the color for a thing that is different from the other things.
COLORREF mark_color();

}  // namespace openpcomm
