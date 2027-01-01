// SPDX-License-Identifier: AGPL-3.0-only
// Text on the clipboard of Windows.
#pragma once

#include <afxwin.h>

#include <string>

#include "openpcomm/bytes.h"

namespace openpcomm {

/// The formats of one content for the clipboard. An empty format does not go
/// to the clipboard.
struct ClipboardContent {
  std::string text;   ///< In UTF-8.
  std::string sylk;   ///< A table for a spreadsheet.
  Bytes biff3;        ///< The same table as a worksheet of Excel.
  std::string link;   ///< The name of a DDE link, with zeros between its parts.
};

/// Replace the content of the clipboard.
/// @param owner    The window that owns the content.
/// @param content  The new content.
/// @return False if a different program uses the clipboard.
bool copy_to_clipboard(CWnd& owner, const ClipboardContent& content);

/// Return the text of the clipboard in UTF-16. It is empty if there is no
/// text.
/// @param owner  The window that reads it.
std::wstring clipboard_text(CWnd& owner);

/// Return true if the clipboard has text.
bool clipboard_has_text();

}  // namespace openpcomm
