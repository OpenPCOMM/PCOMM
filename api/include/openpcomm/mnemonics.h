// SPDX-License-Identifier: AGPL-3.0-only
// The short names of keys in the text for EHLLAPI, for example @E.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "openpcomm/transfer_text.h"

namespace openpcomm {

/// Read the keys of a text.
/// @param text    The text in the code page of Windows.
/// @param escape  The character before each name, usually @.
/// @param page    The code page.
/// @param vt      True for a VT session. Some names have a different function in it.
/// @return The codes of ApiOperation::Press, or no value if a name is not
///         known.
std::optional<std::vector<std::uint32_t>> parse_mnemonics(std::string_view text, char escape, const PcCodePage& page,
                                                          bool vt);

/// Return the name of a key.
/// @param code    The code of the key.
/// @param escape  The character before the name.
/// @param page    The code page for a character.
/// @return The name or the character. An empty text if the key has no name.
std::string mnemonic_of(std::uint32_t code, char escape, const PcCodePage& page);

}  // namespace openpcomm
