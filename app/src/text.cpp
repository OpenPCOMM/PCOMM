// SPDX-License-Identifier: AGPL-3.0-only
#include "text.h"

#include <algorithm>
#include <cstdlib>

#include "openpcomm/bidi.h"
#include "openpcomm/launch.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

std::size_t piece_end(std::wstring_view text, std::size_t start) {
  const auto alone = [text](std::size_t at) {
    return direction_of(static_cast<char16_t>(text[at])) == TextDirection::Right;
  };
  std::size_t end = start + 1;
  while (end < text.size() && !alone(start) && !alone(end)) {
    ++end;
  }
  return end;
}

CString to_window(const std::string& text) {
#ifdef UNICODE
  const int size = static_cast<int>(text.size());
  UINT page = CP_UTF8;
  int length = MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
  if (length == 0) {
    page = CP_ACP;
    length = MultiByteToWideChar(page, 0, text.data(), size, nullptr, 0);
  }
  CString out;
  MultiByteToWideChar(page, 0, text.data(), size, out.GetBuffer(length), length);
  out.ReleaseBuffer(length);
  return out;
#else
  return CString(text.data(), static_cast<int>(text.size()));
#endif
}

std::string from_window(const CString& text) {
#ifdef UNICODE
  std::string out(WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), nullptr, 0, nullptr, nullptr), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, text.GetLength(), out.data(), static_cast<int>(out.size()), nullptr,
                      nullptr);
  return out;
#else
  return {static_cast<LPCTSTR>(text), static_cast<std::size_t>(text.GetLength())};
#endif
}

std::wstring to_wide(std::string_view text) {
  std::wstring out;
  while (!text.empty()) {
    append_utf16(out, take_utf8(text));
  }
  return out;
}

std::string to_utf8(std::wstring_view text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    char32_t character = static_cast<char16_t>(text[i]);
    const bool pair = character >= 0xd800 && character < 0xdc00 && i + 1 < text.size() && text[i + 1] >= 0xdc00 &&
                      text[i + 1] < 0xe000;
    if (pair) {
      character = 0x10000 + ((character & 0x3ff) << 10) + (text[++i] & 0x3ff);
    }
    append_utf8(out, character);
  }
  return out;
}

CString utf8_to_window(std::string_view text) { return CString(to_wide(text).c_str()); }

std::string window_to_utf8(const CString& text) {
#ifdef UNICODE
  return to_utf8(static_cast<LPCTSTR>(text));
#else
  return to_utf8(from_ansi(static_cast<LPCTSTR>(text)));
#endif
}

std::string to_ansi(const std::wstring& text) {
  const int size = static_cast<int>(text.size());
  std::string out(WideCharToMultiByte(CP_ACP, 0, text.data(), size, nullptr, 0, nullptr, nullptr), '\0');
  WideCharToMultiByte(CP_ACP, 0, text.data(), size, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
  return out;
}

std::wstring from_ansi(const std::string& text) {
  const int size = static_cast<int>(text.size());
  std::wstring out(MultiByteToWideChar(CP_ACP, 0, text.data(), size, nullptr, 0), L'\0');
  MultiByteToWideChar(CP_ACP, 0, text.data(), size, out.data(), static_cast<int>(out.size()));
  return out;
}

std::optional<std::string> read_file(const CString& path) {
  CFile file;
  if (!file.Open(path, CFile::modeRead | CFile::shareDenyWrite)) {
    return std::nullopt;
  }
  std::string out(static_cast<std::size_t>(file.GetLength()), '\0');
  out.resize(file.Read(out.data(), static_cast<UINT>(out.size())));
  return out;
}

bool write_file(const CString& path, const std::string& content) {
  CFile file;
  if (!file.Open(path, CFile::modeCreate | CFile::modeWrite)) {
    return false;
  }
  try {
    file.Write(content.data(), static_cast<UINT>(content.size()));
    file.Close();
    return true;
  } catch (CFileException* error) {
    error->Delete();
    return false;
  }
}

CString folder_of(const CString& path) { return path.Left(std::max(path.ReverseFind(kPathSeparator), 0)); }

CString file_title(const CString& path) {
  const CString name = path.Mid(path.ReverseFind(kPathSeparator) + 1);
  const int dot = name.ReverseFind(_T('.'));
  return dot > 0 ? name.Left(dot) : name;
}

std::vector<CString> files_in(const CString& folder, const CString& pattern) {
  std::vector<CString> out;
  CFileFind find;
  for (BOOL more = find.FindFile(folder + kPathSeparator + pattern); more;) {
    more = find.FindNextFile();
    if (!find.IsDirectory()) {
      out.push_back(find.GetFileName());
    }
  }
  return out;
}

CString with_folder(const CString& file, const CString& folder) {
  const bool has_path = file.Find(_T(':')) >= 0 || file.Left(1) == _T("\\") || file.Left(1) == _T("/");
  return has_path ? file : folder + kPathSeparator + file;
}

CString profile_file(const std::string& file, const CString& folder) {
  const auto variable = [](const std::string& name) -> std::optional<std::string> {
#ifdef _WIN32
    TCHAR value[MAX_PATH] = {};
    const DWORD length = ::GetEnvironmentVariable(to_window(name), value, MAX_PATH);
    return length > 0 && length < MAX_PATH ? std::optional(from_window(value)) : std::nullopt;
#else
    const char* const value = std::getenv(name.c_str());
    return value != nullptr ? std::optional<std::string>(value) : std::nullopt;
#endif
  };
  return with_folder(to_window(expand_variables(file, variable)), folder);
}

}  // namespace openpcomm
