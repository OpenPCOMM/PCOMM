// SPDX-License-Identifier: AGPL-3.0-only
// The window that paints the screen of a session and the operator
// information area (OIA).
#pragma once

#include <afxwin.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openpcomm/keyboard_map.h"
#include "openpcomm/profile.h"
#include "openpcomm/session.h"

namespace openpcomm {

/// Paints a session and sends the keys to it. It paints only the cells
/// that changed.
class TerminalView : public CWnd {
 public:
  /// Make the window.
  /// @param parent  The frame.
  /// @param id      The number of the window.
  BOOL create(CWnd* parent, UINT id);
  /// Select the session to show. The view does not own it.
  void set_session(Session* session);
  /// Set the font, the colors and the cursor.
  void set_appearance(const Appearance& appearance);
  /// Set the functions of the keys.
  void set_keyboard(KeyboardMap map) { keyboard_map_ = std::move(map); }
  /// Set the function to call for a command or a macro. The view itself does
  /// the other actions.
  void set_action_handler(std::function<void(const Action&)> handler) { on_action_ = std::move(handler); }
  /// Set the function to call after the user pressed a key.
  void set_input_handler(std::function<void()> handler) { on_input_ = std::move(handler); }

  /// Paint the parts that changed after the last call.
  void refresh();
  /// Do a key function, as the keyboard does.
  void press(Key key);
  /// Do the action of a key, of a button or of the mouse.
  void perform(const Action& action);
  /// Return the size that the window needs for the font.
  CSize ideal_size() const;
  /// Paint the full screen many times.
  /// @return The time for one full screen, in milliseconds.
  double measure_paint();

 protected:
  afx_msg void OnPaint();
  afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
  afx_msg void OnSize(UINT type, int width, int height);
  afx_msg void OnTimer(UINT_PTR id);
  afx_msg void OnSetFocus(CWnd* old);
  afx_msg void OnKillFocus(CWnd* next);
  afx_msg void OnKeyDown(UINT key, UINT repeat, UINT flags);
  afx_msg void OnKeyUp(UINT key, UINT repeat, UINT flags);
  afx_msg void OnSysKeyDown(UINT key, UINT repeat, UINT flags);
  afx_msg void OnChar(UINT character, UINT repeat, UINT flags);
  afx_msg void OnLButtonDown(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Left, MouseEvent::Action::Press, flags, point);
  }
  afx_msg void OnLButtonUp(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Left, MouseEvent::Action::Release, flags, point);
  }
  afx_msg void OnLButtonDblClk(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Left, MouseEvent::Action::DoubleClick, flags, point);
  }
  afx_msg void OnRButtonDown(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Right, MouseEvent::Action::Press, flags, point);
  }
  afx_msg void OnRButtonUp(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Right, MouseEvent::Action::Release, flags, point);
  }
  afx_msg void OnRButtonDblClk(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Right, MouseEvent::Action::DoubleClick, flags, point);
  }
  afx_msg void OnMButtonDown(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Middle, MouseEvent::Action::Press, flags, point);
  }
  afx_msg void OnMButtonUp(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Middle, MouseEvent::Action::Release, flags, point);
  }
  afx_msg void OnMButtonDblClk(UINT flags, CPoint point) {
    send_mouse(MouseEvent::Button::Middle, MouseEvent::Action::DoubleClick, flags, point);
  }
  afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint point);
  afx_msg void OnVScroll(UINT code, UINT position, CScrollBar* bar);
  afx_msg UINT OnGetDlgCode() { return DLGC_WANTALLKEYS; }
  DECLARE_MESSAGE_MAP()

 private:
  void select_font();
  void make_font(int height);
  void place_cells();
  CRect cell_rect(int row, int column, int length = 1) const;
  CFont& font_for(const DisplayCell& cell);
  int oia_top() const;
  COLORREF color(Color value) const;

  void paint_all(CDC& dc, const CRect& area);
  void paint_cells(CDC& dc, int row, int column, int length);
  void paint_oia(CDC& dc);
  void invert_overlay(CDC& dc);
  void show_overlay(CDC& dc);
  void hide_overlay(CDC& dc);
  void scroll(int rows);
  void show_scroll_bar();
  void type(char32_t character);
  void key_down(UINT key, UINT flags);
  bool handle_key(UINT key, UINT flags);
  KeyboardType keyboard() const;
  int position_at(CPoint point) const;
  void send_mouse(MouseEvent::Button button, MouseEvent::Action action, UINT flags, CPoint point);

  Session* session_ = nullptr;
  Appearance appearance_;
  std::function<void()> on_input_;
  std::function<void(const Action&)> on_action_;
  KeyboardMap keyboard_map_;
  ScreenImage image_;
  OperatorInfo info_;
  void paint_text(CDC& dc, const DisplayCell& look, const CRect& rect, const std::vector<wchar_t>& text);
  void paint_bitmap(CDC& dc, const CRect& cell, char32_t character, bool bold, COLORREF foreground,
                    COLORREF background);

  CFont font_;
  /// The fonts for bold, italic and large characters. The view makes each
  /// one when it is necessary for the first time.
  std::map<int, CFont> other_fonts_;
  CSize cell_{8, 16};
  int ascent_ = 12;
  CPoint origin_;
  bool has_blink_ = false;     ///< The screen has blinking characters.
  bool blink_hidden_ = false;  ///< The blinking characters do not show now.
  bool cursor_hidden_ = false;
  bool overlay_shown_ = false;
  bool overlay_has_cursor_ = true;  ///< The host did not hide the cursor.
  std::pair<int, int> scroll_bar_{-1, -1};  ///< The values that it shows: old rows and place.
  CPoint overlay_;             ///< The cell of the cursor: column and row.
  /// A Ctrl key that is down while no other key came.
  std::optional<KeyChord> control_key_;
  bool skip_character_ = false;  ///< The last key had a function, thus its character has none.
};

}  // namespace openpcomm
