// SPDX-License-Identifier: AGPL-3.0-only
// The character set of the PC in text mode.
#pragma once

#include <cstdint>

namespace openpcomm::dos {

/// Change a Unicode character to code page 437. A letter that the code page
/// does not have becomes the letter without its accent. Each other character
/// becomes "?".
std::uint8_t to_cp437(char32_t character);
/// Change a character of code page 437 to Unicode.
char32_t from_cp437(std::uint8_t character);

}  // namespace openpcomm::dos
