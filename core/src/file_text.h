// SPDX-License-Identifier: AGPL-3.0-only
// Changes the text of files to UTF-8.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace openpcomm {

/// Change UTF-16 text with a byte order mark to UTF-8. Remove the byte
/// order mark of UTF-8 text. Other text does not change.
std::string decode_marked_text(const std::string& bytes);
/// Change the text of a file to UTF-8. Text without a byte order mark that
/// is not UTF-8 is in the code page 1252.
std::string decode_text(const std::string& bytes);
/// Return the Unicode character of a byte in the code page 1252, which
/// Windows calls ANSI.
char32_t from_ansi(std::uint8_t byte);

}  // namespace openpcomm
