// SPDX-License-Identifier: AGPL-3.0-only
#include "text.h"

namespace openpcomm {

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

CString file_title(const CString& path) {
  const CString name = path.Mid(path.ReverseFind(_T('\\')) + 1);
  const int dot = name.ReverseFind(_T('.'));
  return dot > 0 ? name.Left(dot) : name;
}

}  // namespace openpcomm
