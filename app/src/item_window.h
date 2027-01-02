// SPDX-License-Identifier: AGPL-3.0-only
// The base of the windows that show pictures of keys or buttons.
#pragma once

#include <afxwin.h>

#include "accessibility.h"

namespace openpcomm {

/// Put a window in the place of a control of a dialog.
/// @param window  The new window, not made.
/// @param dialog  The dialog.
/// @param id      The number of the control. The window gets this number, and
///                the place of the control for the key Tab.
/// @return False if there is an error.
bool replace_control(CWnd& window, CWnd& dialog, int id);

/// A window with parts that the user selects with the mouse or the arrow
/// keys. A screen reader can read the parts.
class ItemWindow : public WithAccessibility<CWnd> {
 public:
  std::string accessible_name() const override;
  int accessible_focus() const override { return selected_item(); }
  void press_accessible(int index) override { select_item(index); }

 protected:
  /// Return the number of the selected part, or -1.
  virtual int selected_item() const = 0;
  /// Select a part, as a click does.
  virtual void select_item(int index) = 0;
  /// Return the part at a point, or -1.
  int item_at(CPoint point) const;
  /// Draw the frame that shows where the keys go.
  void paint_focus(CDC& dc) const;
  /// Return true if the key Tab goes to this window.
  bool takes_keys() const { return (GetStyle() & WS_TABSTOP) != 0; }

  afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
  afx_msg UINT OnGetDlgCode() { return DLGC_WANTARROWS; }
  afx_msg void OnKeyDown(UINT key, UINT repeat, UINT flags);
  afx_msg void OnSetFocus(CWnd* old);
  afx_msg void OnKillFocus(CWnd* next);
  DECLARE_MESSAGE_MAP()

 private:
  int neighbor(CSize direction) const;
};

}  // namespace openpcomm
