// SPDX-License-Identifier: AGPL-3.0-only
// The input method of the operating system, for Chinese, Japanese and Korean.
#pragma once

#include <afxwin.h>

#include <string>

namespace openpcomm {

/// Puts the input method of Windows at the cursor of a window, and reads its
/// text. Windows can lack input methods. Then the functions do nothing.
class InputMethod {
 public:
  /// @param window  The window that gets the keys.
  explicit InputMethod(CWnd& window) : window_(window) {}

  /// Show the text that the user composes at a place.
  /// @param place  The upper left corner of the cursor, in the window.
  /// @param font   The font for the text.
  void place(CPoint place, CFont& font) const;
  /// Return the text that the user completed.
  std::wstring result() const;

 private:
  CWnd& window_;
};

}  // namespace openpcomm
