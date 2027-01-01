// SPDX-License-Identifier: AGPL-3.0-only
// Fonts for languages that the usual font possibly does not have.
#pragma once

#include <afxwin.h>

#include "openpcomm/bidi.h"

namespace openpcomm {

/// Return the character set of Windows for the language of a session.
/// @param code_page  The host code page. Other code pages use the language of
///                   Windows, if it is Chinese, Japanese or Korean.
BYTE language_charset(int code_page);

/// Return true if a character with the width of a letter needs a font for
/// language_charset(): the small Katakana, and Arabic and Hebrew letters.
inline bool needs_language_font(char32_t character) {
  return (character >= 0xff61 && character <= 0xff9f) || direction_of(character) == TextDirection::Right;
}

}  // namespace openpcomm
