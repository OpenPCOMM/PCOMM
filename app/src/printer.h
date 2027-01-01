// SPDX-License-Identifier: AGPL-3.0-only
// Prints text on a printer of Windows.
#pragma once

#include <afxwin.h>

#include <string>

namespace openpcomm {

/// Print text on the default printer, in a font with a fixed width. A line
/// with more than 80 characters makes the font smaller.
/// @param title  The name of the job.
/// @param text   The text, in UTF-8. Refer to PrintText.
/// @return The cause of an error, or an empty text.
CString print_text(const CString& title, const std::string& text);

}  // namespace openpcomm
