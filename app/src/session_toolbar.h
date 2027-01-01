// SPDX-License-Identifier: AGPL-3.0-only
// The toolbar of the session window.
#pragma once

#include <afxwin.h>
#include <afxext.h>

namespace openpcomm {

/// A toolbar that has a short text below the picture of each button.
class SessionToolbar : public CToolBar {
 public:
  /// Make the toolbar with its buttons.
  /// @param parent  The frame.
  /// @return False if there is an error.
  bool create(CWnd* parent);
  /// Return the width that shows all buttons, in pixels.
  int full_width() const;
};

}  // namespace openpcomm
