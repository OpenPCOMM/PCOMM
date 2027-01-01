// SPDX-License-Identifier: AGPL-3.0-only
#include "clipboard.h"

#include <algorithm>

#include "text.h"

namespace openpcomm {

namespace {

/// Keeps the clipboard open while the object exists.
class OpenClipboard {
 public:
  /// @param owner  The window that uses the clipboard.
  explicit OpenClipboard(CWnd& owner) : open_(owner.OpenClipboard() != 0) {}
  ~OpenClipboard() {
    if (open_) {
      ::CloseClipboard();
    }
  }
  OpenClipboard(const OpenClipboard&) = delete;
  OpenClipboard& operator=(const OpenClipboard&) = delete;
  explicit operator bool() const { return open_; }

 private:
  bool open_;
};

/// Give text to the open clipboard.
/// @param format  The format of Windows for the type of the characters.
/// @return False if there is an error.
template <typename Char>
bool put(UINT format, const std::basic_string<Char>& text) {
  const std::size_t size = (text.size() + 1) * sizeof(Char);
  const HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, size);
  if (memory == nullptr) {
    return false;
  }
  memcpy(::GlobalLock(memory), text.c_str(), size);
  ::GlobalUnlock(memory);
  if (::SetClipboardData(format, memory) == nullptr) {
    ::GlobalFree(memory);
    return false;
  }
  return true;  // Now the clipboard owns the memory.
}

/// Return text from the open clipboard, or an empty text.
/// @param format  The format of Windows for the type of the characters.
template <typename Char>
std::basic_string<Char> get(UINT format) {
  std::basic_string<Char> out;
  const HGLOBAL memory = ::GetClipboardData(format);
  if (memory == nullptr) {
    return out;
  }
  if (const auto* text = static_cast<const Char*>(::GlobalLock(memory))) {
    // A different program can forget the zero at the end.
    out.assign(text, ::GlobalSize(memory) / sizeof(Char));
    out.resize(std::min(out.find(Char{}), out.size()));
    ::GlobalUnlock(memory);
  }
  return out;
}

}  // namespace

bool copy_to_clipboard(CWnd& owner, const std::string& text) {
  const std::wstring wide = to_wide(text);
  const OpenClipboard clipboard(owner);
  if (!clipboard || !::EmptyClipboard()) {
    return false;
  }
  // Windows 95 does not make one format from the other.
  return put(CF_UNICODETEXT, wide) && put(CF_TEXT, to_ansi(wide));
}

std::wstring clipboard_text(CWnd& owner) {
  const OpenClipboard clipboard(owner);
  if (!clipboard) {
    return {};
  }
  return ::IsClipboardFormatAvailable(CF_UNICODETEXT) ? get<wchar_t>(CF_UNICODETEXT)
                                                      : from_ansi(get<char>(CF_TEXT));
}

bool clipboard_has_text() {
  return ::IsClipboardFormatAvailable(CF_UNICODETEXT) || ::IsClipboardFormatAvailable(CF_TEXT);
}

}  // namespace openpcomm
