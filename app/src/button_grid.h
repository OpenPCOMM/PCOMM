// SPDX-License-Identifier: AGPL-3.0-only
// A window with rows of buttons. The pop-up keypad and its setup use it.
#pragma once

#include <afxwin.h>

#include <functional>

#include "openpcomm/keypad.h"

namespace openpcomm {

/// Put a window in the place of a control of a dialog.
/// @param window  The new window, not made.
/// @param dialog  The dialog.
/// @param id      The number of the control. The window gets this number.
/// @return False if there is an error.
bool replace_control(CWnd& window, CWnd& dialog, int id);

/// Return the text to show on a button, in the language of the program. The
/// text that a button types and the name of a macro do not change.
CString button_text(const ActionButton& button);

/// Shows the buttons of one pad.
class ButtonGrid : public CWnd {
 public:
  /// @param selects  True if a click selects a button. Else a click presses
  ///                 it, and the button goes up again.
  explicit ButtonGrid(bool selects) : selects_(selects) {}

  /// Set the function to call after a click on a button.
  void set_click_handler(std::function<void(int)> handler) { on_click_ = std::move(handler); }
  /// Set the function to call after a click with the right mouse button.
  void set_help_handler(std::function<void(int)> handler) { on_help_ = std::move(handler); }
  /// Show buttons.
  /// @param buttons  The buttons, row after row.
  /// @param columns  The number of buttons in a row.
  void show(Keypad::Pad buttons, int columns);
  /// Return the number of the selected button.
  int selected() const { return selected_; }
  /// Select a button.
  void select(int index);

 protected:
  afx_msg void OnPaint();
  afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
  afx_msg void OnLButtonDown(UINT flags, CPoint point);
  afx_msg void OnLButtonDblClk(UINT flags, CPoint point) { OnLButtonDown(flags, point); }
  afx_msg void OnLButtonUp(UINT flags, CPoint point);
  afx_msg void OnRButtonUp(UINT flags, CPoint point);
  /// Keep the keyboard in the session.
  afx_msg int OnMouseActivate(CWnd*, UINT, UINT) { return MA_NOACTIVATE; }
  DECLARE_MESSAGE_MAP()

 private:
  CRect rect_of(int index) const;
  int index_at(CPoint point) const;

  bool selects_;
  Keypad::Pad buttons_;
  int columns_ = 1;
  int selected_ = -1;
  int pressed_ = -1;
  std::function<void(int)> on_click_, on_help_;
};

/// The pop-up keypad: a small window above the session.
class KeypadWindow : public CWnd {
 public:
  KeypadWindow() = default;
  /// Set the functions to call.
  /// @param press  Does the action of a button.
  /// @param help   Shows the name of an action.
  void set_handlers(std::function<void(const Action&)> press, std::function<void(const Action&)> help);
  /// Show a keypad. The user closes it, or it closes with its owner.
  /// @param owner  The window of the session.
  /// @param place  The left top corner on the display.
  void open(CWnd& owner, CPoint place, Keypad keypad);
  /// Return true if the keypad shows.
  bool is_open() const { return GetSafeHwnd() != nullptr; }

 protected:
  afx_msg int OnMouseActivate(CWnd*, UINT, UINT) { return MA_NOACTIVATE; }
  afx_msg void OnClose() { DestroyWindow(); }
  afx_msg void OnNcLButtonDown(UINT hit, CPoint point);
  DECLARE_MESSAGE_MAP()

 private:
  void show_pad(int pad);

  Keypad keypad_;
  int pad_ = 0;  ///< The pad that showed last.
  ButtonGrid tabs_{true};
  ButtonGrid buttons_{false};
  std::function<void(const Action&)> on_press_, on_help_;
};

}  // namespace openpcomm
