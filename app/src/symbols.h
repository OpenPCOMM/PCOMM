// SPDX-License-Identifier: AGPL-3.0-only
// The characters that the program paints itself: lines, boxes and the parts
// of controls. Many fonts do not have them, and lines from a font have
// spaces between the rows.
#pragma once

#include <afxwin.h>

namespace openpcomm {

/// Return true if paint_symbol() paints a character.
bool is_symbol(char32_t character);

/// Paint a symbol. The cell already has its background.
/// @param dc          The device context.
/// @param cell        The rectangle of the cell.
/// @param character   The character.
/// @param foreground  The color of the symbol.
/// @param background  The color behind it.
void paint_symbol(CDC& dc, const CRect& cell, char32_t character, COLORREF foreground, COLORREF background);

}  // namespace openpcomm
