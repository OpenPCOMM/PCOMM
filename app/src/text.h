// SPDX-License-Identifier: AGPL-3.0-only
// Changes text between the libraries and Windows, and reads and writes files.
#pragma once

#include <afxwin.h>

#include <optional>
#include <string>

namespace openpcomm {

/// Change text of the libraries to text for Windows. In the Unicode
/// program, text that is not UTF-8 uses the code page of Windows. The ANSI
/// program keeps the bytes, because Windows 95 does not know UTF-8.
CString to_window(const std::string& text);
/// Change text from Windows to text for the libraries.
std::string from_window(const CString& text);

/// Read a complete file.
/// @return No value if there is an error.
std::optional<std::string> read_file(const CString& path);
/// Write a complete file.
/// @return False if there is an error.
bool write_file(const CString& path, const std::string& content);

/// Return the name of a file without its directory and its extension.
CString file_title(const CString& path);

}  // namespace openpcomm
