// SPDX-License-Identifier: AGPL-3.0-only
// Compares a picture with an approved one in the directory data/pictures.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "openpcomm/screen.h"

namespace test {

/// Return the last bytes of a number, for the data of a host.
/// @param value  The number. It can be negative.
/// @param bytes  The number of bytes.
std::string hex(int value, int bytes);

/// Compare a picture with a file.
/// @param size   The size in pixels.
/// @param color  Returns the color of a pixel, from its column and row.
/// @param name   The name of the file, without its extension.
/// @return True if they are the same. If not, the function writes the picture
///         to the current directory. Look at it with tools/show-picture.py.
bool matches_picture(openpcomm::ScreenSize size, const std::function<std::uint32_t(int, int)>& color,
                     const std::string& name);

}  // namespace test
