// SPDX-License-Identifier: AGPL-3.0-only
// Text on the clipboard of Windows.
#pragma once

#include <afxwin.h>

#include <string>

namespace openpcomm {

/// Replace the content of the clipboard.
/// @param owner  The window that owns the content.
/// @param text   The text, in UTF-8.
/// @return False if a different program uses the clipboard.
bool copy_to_clipboard(CWnd& owner, const std::string& text);

/// Return the text of the clipboard in UTF-16. It is empty if there is no
/// text.
/// @param owner  The window that reads it.
std::wstring clipboard_text(CWnd& owner);

/// Return true if the clipboard has text.
bool clipboard_has_text();

}  // namespace openpcomm
