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

#include "accessibility.h"
#include "input_method.h"
#include "openpcomm/keyboard_map.h"
#include "openpcomm/mouse_map.h"
#include "openpcomm/profile.h"
#include "openpcomm/session.h"

namespace openpcomm {

/// Paints a session and sends the keys to it. It paints only the cells
/// that changed.
class TerminalView : public WithAccessibility<CWnd> {
 public:
  /// Make the window.
  /// @param parent  The frame.
  /// @param id      The number of the window.
  BOOL create(CWnd* parent, UINT id);
  /// Select the session to show. The view does not own it.
  /// @param session    The session, or nullptr.
  /// @param code_page  The host code page, or 0. It selects the font for wide
  ///                   characters.
  void set_session(Session* session, int code_page = 0);
  /// Set the font, the colors and the cursor.
  void set_appearance(const Appearance& appearance);
  /// Set the functions of the keys.
  void set_keyboard(KeyboardMap map) { keyboard_map_ = std::move(map); }
  /// Set the function to call for a command or a macro. The view itself does
  /// the other actions.
  void set_action_handler(std::function<void(const Action&)> handler) { on_action_ = std::move(handler); }
  /// Set the function to call after the user marked a block with the mouse.
  void set_mark_handler(std::function<void()> handler) { on_mark_ = std::move(handler); }
  /// Set the function that gets each click before the session.
  /// @param handler  Gets the position from 0. It returns true if the click
  ///                 had a function.
  void set_click_handler(std::function<bool(const MouseClick&, int)> handler) { on_click_ = std::move(handler); }
  /// Set the function that gets each click before the other functions. If it
  /// returns true, the click has no other effect.
  void set_click_filter(std::function<bool(const MouseClick&, int)> filter) { filter_click_ = std::move(filter); }
  /// Show places as buttons.
  /// @param source  Returns the places after each change of the screen, or an
  ///                empty function.
  void set_hotspots(std::function<std::vector<CellRun>()> source);
  /// Set the function to call after the user pressed a key.
  void set_input_handler(std::function<void()> handler) { on_input_ = std::move(handler); }

  /// Set the function that gets each key of the user before the session.
  /// @param filter  Gets the code of the key for programs. It returns true if
  ///                the session must not do the key.
  void set_key_filter(std::function<bool(std::uint32_t)> filter) { key_filter_ = std::move(filter); }
  /// Set the function to call after the host sounded the alarm.
  void set_alarm_handler(std::function<void()> handler) { on_alarm_ = std::move(handler); }

  /// Return the size of one character.
  CSize cell_size() const { return cell_; }
  /// Return the rectangle of the characters, without the information area.
  CRect screen_rect() const { return {origin_, CSize(image_.columns() * cell_.cx, image_.rows() * cell_.cy)}; }

  /// Paint the parts that changed after the last call.
  void refresh();
  /// Do a key function, as the keyboard does.
  void press(Key key);
  /// Move the cursor to a position, as a click does.
  void click(int position);
  /// Do the action of a key, of a button or of the mouse.
  void perform(const Action& action);
  /// Set the function that learns about each function of the program and each
  /// macro before the view does it.
  void set_command_listener(std::function<void(const Action&)> listener) { on_command_ = std::move(listener); }
  /// Return the marked block, or no value.
  std::optional<Block> mark() const;
  /// Mark a block, or remove the mark.
  void set_mark(std::optional<Block> block);
  /// Return the size that the window needs for the font.
  CSize ideal_size() const;
  /// Return a picture of the screen, without the cursor and the mark.
  PrintPicture picture();

  // A screen reader gets the rows of the screen and the information area.
  std::string accessible_name() const override;
  std::string accessible_value() const override;
  int accessible_count() const override { return image_.rows() == 0 ? 0 : image_.rows() + 1; }
  AccessibleItem accessible_item(int index) const override;
  int accessible_focus() const override { return image_.rows() == 0 ? -1 : overlay_.y; }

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
  afx_msg LRESULT OnStartComposition(WPARAM first, LPARAM second);
  afx_msg LRESULT OnComposition(WPARAM first, LPARAM changes);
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
  afx_msg void OnMouseMove(UINT flags, CPoint point);
  afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint point);
  afx_msg void OnVScroll(UINT code, UINT position, CScrollBar* bar);
  afx_msg UINT OnGetDlgCode() { return DLGC_WANTALLKEYS; }
  DECLARE_MESSAGE_MAP()

 private:
  void select_font();
  void make_font(int height);
  void place_cells();
  CRect cell_rect(int row, int column, int length = 1) const;
  CFont& font_for(const DisplayCell& cell, bool special);
  int oia_top() const;
  COLORREF color(Color value) const;
  COLORREF text_color(COLORREF text, COLORREF background) const;
  std::string row_text(int row) const;
  std::string oia_line() const;
  void place_caret();
  void tell_screen_reader(const std::vector<CellRun>& runs, bool info_changed);

  void paint_all(CDC& dc, const CRect& area);
  void paint_cells(CDC& dc, int row, int column, int length);
  void paint_oia(CDC& dc);
  void invert_overlay(CDC& dc);
  void show_overlay(CDC& dc);
  void hide_overlay(CDC& dc);
  void scroll(int rows);
  void show_scroll_bar();
  void type(char32_t character);
  void type_unit(wchar_t unit);
  void place_input_method();
  void key_down(UINT key, UINT flags);
  bool handle_key(UINT key, UINT flags);
  KeyboardType keyboard() const;
  int position_at(CPoint point) const;
  CPoint cell_at(CPoint point) const;
  CPoint cursor_cell() const;
  std::vector<CellRun> find_hotspots() const;
  void show_mark(std::optional<Block> block);
  bool mark_command(Command command);
  void release_mark_button(CPoint point);
  void paint_hotspots(CDC& dc);
  void tell_mouse(MouseEvent::Button button, MouseEvent::Action action, bool shift, int position);
  void send_mouse(MouseEvent::Button button, MouseEvent::Action action, UINT flags, CPoint point);

  Session* session_ = nullptr;
  Appearance appearance_;
  bool high_contrast_ = false;      ///< The colors are the ones of Windows.
  Appearance::Colors colors_ = Appearance::default_colors();  ///< The colors that show now.
  int told_row_ = -1;               ///< The row that the screen reader knows.
  std::function<void()> on_input_;
  std::function<void(const Action&)> on_action_;
  std::function<void(const Action&)> on_command_;
  std::function<void()> on_mark_;
  std::function<bool(const MouseClick&, int)> filter_click_;
  bool filtered_ = false;  ///< The filter took the last click, thus also its release.
  std::function<void()> on_alarm_;
  std::function<bool(std::uint32_t)> key_filter_;
  std::function<bool(const MouseClick&, int)> on_click_;
  std::function<std::vector<CellRun>()> hotspot_source_;
  std::vector<CellRun> hotspots_;  ///< The places that show as buttons.
  KeyboardMap keyboard_map_;
  ScreenImage image_;
  OperatorInfo info_;
  void paint_text(CDC& dc, const DisplayCell& look, const CRect& rect, const std::vector<wchar_t>& text, bool special);
  void paint_pictures(CDC& dc, const CRect& cells, int position, int count, COLORREF foreground, COLORREF background);
  void paint_bitmap(CDC& dc, const CRect& cell, char32_t character, bool bold, COLORREF foreground,
                    COLORREF background);

  CFont font_;
  CFont oia_font_;  ///< The font with the letters of the language of the program.
  /// The fonts for bold, italic and large characters. The view makes each
  /// one when it is necessary for the first time.
  std::map<int, CFont> other_fonts_;
  CSize cell_{8, 16};
  int ascent_ = 12;
  BYTE language_charset_ = DEFAULT_CHARSET;  ///< The character set of the language.
  CPoint origin_;
  bool has_blink_ = false;     ///< The screen has blinking characters.
  bool blink_hidden_ = false;  ///< The blinking characters do not show now.
  bool cursor_hidden_ = false;
  bool overlay_shown_ = false;
  bool overlay_has_cursor_ = true;  ///< The host did not hide the cursor.
  std::pair<int, int> scroll_bar_{-1, -1};  ///< The values that it shows: old rows and place.
  CPoint overlay_;             ///< The cell of the cursor: column and row.
  bool overlay_is_wide_ = false;  ///< The cursor is on a character with two cells.
  InputMethod input_method_{*this};
  wchar_t first_unit_ = 0;     ///< The first half of a character that came in two messages.
  /// What the left button does while it is down.
  enum class Drag : std::uint8_t { None, Press, Mark, Move };
  Drag drag_ = Drag::None;
  bool drag_control_ = false;  ///< Ctrl was down when the button went down.
  bool drag_shift_ = false;    ///< Shift was down when the button went down.
  CPoint drag_from_;           ///< The cell where the button went down: column and row.
  std::optional<Block> mark_;  ///< The block where the view shows it.
  CPoint mark_from_, mark_to_;  ///< Two corners of the mark. The keys move the second one.
  /// A Ctrl key that is down while no other key came.
  std::optional<KeyChord> control_key_;
  bool skip_character_ = false;  ///< The last key had a function, thus its character has none.
};

}  // namespace openpcomm
