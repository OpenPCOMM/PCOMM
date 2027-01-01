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

/// Give data to the open clipboard.
/// @param format  The format of Windows.
/// @param data    The data: a text or a list of bytes. A zero follows it.
/// @return False if there is an error.
template <typename Data>
bool put(UINT format, const Data& data) {
  const std::size_t size = data.size() * sizeof(data[0]);
  // The new memory has only zeros.
  const HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size + sizeof(data[0]));
  if (memory == nullptr) {
    return false;
  }
  memcpy(::GlobalLock(memory), data.data(), size);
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

bool copy_to_clipboard(CWnd& owner, const ClipboardContent& content) {
  const std::wstring wide = to_wide(content.text);
  const OpenClipboard clipboard(owner);
  if (!clipboard || !::EmptyClipboard()) {
    return false;
  }
  // A spreadsheet uses the first format that it knows.
  const bool ready = (content.biff3.empty() || put(::RegisterClipboardFormat(_T("Biff3")), content.biff3)) &&
                     (content.sylk.empty() || put(CF_SYLK, content.sylk)) &&
                     (content.link.empty() || put(::RegisterClipboardFormat(_T("Link")), content.link));
  // Windows 95 does not make one text format from the other.
  return ready && put(CF_UNICODETEXT, wide) && put(CF_TEXT, to_ansi(wide));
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
