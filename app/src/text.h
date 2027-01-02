// SPDX-License-Identifier: AGPL-3.0-only
// Changes text between the libraries and Windows, and reads and writes files.
#pragma once

#include <afxwin.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace openpcomm {

/// Change text of the libraries to text for Windows. In the Unicode
/// program, text that is not UTF-8 uses the code page of Windows. The ANSI
/// program keeps the bytes, because Windows 95 does not know UTF-8.
CString to_window(const std::string& text);
/// Change text from Windows to text for the libraries.
std::string from_window(const CString& text);

/// Add a character to text in UTF-16. A large character needs two units.
/// @param out        The text: a container of wchar_t.
/// @param character  The Unicode number of the character.
template <typename Text>
void append_utf16(Text& out, char32_t character) {
  if (character < 0x10000) {
    out.push_back(static_cast<wchar_t>(character));
  } else {
    out.push_back(static_cast<wchar_t>(0xd7c0 + (character >> 10)));
    out.push_back(static_cast<wchar_t>(0xdc00 | (character & 0x3ff)));
  }
}

/// Return the end of the characters that one call can paint. Windows changes
/// the order of Arabic and Hebrew letters that go together, thus each one of
/// them needs its own call.
/// @param text   The characters in UTF-16.
/// @param start  The first character.
std::size_t piece_end(std::wstring_view text, std::size_t start);

// Windows 95 does not know UTF-8, thus these two functions do not use it.

/// Change UTF-8 to UTF-16.
std::wstring to_wide(std::string_view text);
/// Change UTF-16 to UTF-8.
std::string to_utf8(std::wstring_view text);

/// Change UTF-8 to text for Windows, also in the ANSI program.
CString utf8_to_window(std::string_view text);
/// Change text from Windows to UTF-8, also in the ANSI program.
std::string window_to_utf8(const CString& text);

/// Change UTF-16 to the code page of Windows.
std::string to_ansi(const std::wstring& text);
/// Change text in the code page of Windows to UTF-16.
std::wstring from_ansi(const std::string& text);

/// Read a complete file.
/// @return No value if there is an error.
std::optional<std::string> read_file(const CString& path);
/// Write a complete file.
/// @return False if there is an error.
bool write_file(const CString& path, const std::string& content);

/// The character between two folders of a path.
#ifdef _WIN32
inline constexpr TCHAR kPathSeparator = _T('\\');
#else
inline constexpr TCHAR kPathSeparator = _T('/');
#endif

/// Return the folder of a path, or an empty text for a name without a folder.
CString folder_of(const CString& path);

/// Put the full path before a file name that has none.
/// @param file    The name or the path of a file.
/// @param folder  The folder for a name without a path.
CString with_folder(const CString& file, const CString& folder);

/// Return the path of a file that a profile names. The name can contain
/// environment variables, for example %MAPS%.
/// @param file    The name or the path in the profile.
/// @param folder  The folder for a name without a path.
CString profile_file(const std::string& file, const CString& folder);

/// Return the names of the files in a folder.
/// @param pattern  The pattern for the names, for example *.ws.
std::vector<CString> files_in(const CString& folder, const CString& pattern);

/// Return the name of a file without its directory and its extension.
CString file_title(const CString& path);

}  // namespace openpcomm
