// SPDX-License-Identifier: AGPL-3.0-only
// The structured fields that make and remove windows.
#pragma once

#include "openpcomm/screen5250.h"

namespace openpcomm {

/// Make a window: draw the border and clear the area in it.
/// @param screen   The screen that changes.
/// @param address  The position of the upper left attribute. -1 is the
///                 column before the first position.
/// @param field    The structured field Create Window.
void create_window(Screen5250& screen, int address, ByteView field);

/// Forget a window. The display does not change.
/// @param screen   The screen.
/// @param address  The position from Create Window.
/// @param field    The structured field Remove GUI Window.
void remove_window(Screen5250& screen, int address, ByteView field);

}  // namespace openpcomm
