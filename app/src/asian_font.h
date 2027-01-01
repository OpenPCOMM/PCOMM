// SPDX-License-Identifier: AGPL-3.0-only
// Fonts for Chinese, Japanese and Korean characters.
#pragma once

#include <afxwin.h>

namespace openpcomm {

/// Return the character set of Windows for the wide characters of a session.
/// @param code_page  The host code page. Other code pages use the language of
///                   Windows.
BYTE asian_charset(int code_page);

/// Return true if a character needs a font for asian_charset(), although it
/// has the width of a letter: the small Katakana.
constexpr bool is_asian_half(char32_t character) { return character >= 0xff61 && character <= 0xff9f; }

}  // namespace openpcomm
