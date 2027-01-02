// SPDX-License-Identifier: AGPL-3.0-only
// The parts, the place and the full screen of the window of a session.
#pragma once

#include <afxwin.h>
#include <afxext.h>

#include <functional>

#include "openpcomm/profile.h"
#include "openpcomm/window_views.h"
#include "session_toolbar.h"
#include "terminal_view.h"

namespace openpcomm {

/// Shows and hides the parts of a session window.
class WindowController {
 public:
  /// @param frame       The window of the session.
  /// @param view        The view in the window.
  /// @param toolbar     The toolbar of the window.
  /// @param status_bar  The status bar of the window.
  /// @param profile     The settings of the session.
  WindowController(CFrameWnd& frame, TerminalView& view, ToolbarController& toolbar, CStatusBar& status_bar,
                   Profile& profile)
      : frame_(frame), view_(view), toolbar_(toolbar), status_bar_(status_bar), profile_(profile) {}

  /// Set the function that gives the folder for files without a path.
  void set_folder(std::function<CString()> folder) { folder_ = std::move(folder); }
  /// Use the new window: keep its menu, and add commands to its system menu.
  void attach();
  /// Show the parts and the icon that the settings select.
  void use_settings();
  /// Copy the parts that show now, and the place of the window, to the
  /// settings.
  void read_state();
  /// Make the window as large as the font needs. An automatic font starts
  /// with its usual size.
  void fit();

  /// Return the menu of the window. It is there also if it does not show.
  CMenu& menu() { return *CMenu::FromHandle(menu_); }
  /// Show or hide the menu bar.
  void toggle_menu_bar();
  /// Return true if the session uses the full screen.
  bool full_screen() const { return full_screen_; }
  /// Start or end the full screen.
  void toggle_full_screen();
  /// Show the menu with the most important commands near the pointer.
  void show_popup_menu();
  /// Write the state of the commands in the system menu before it opens.
  void update_system_menu(CMenu& menu) const;
  /// Do a command of the system menu.
  /// @param id  The parameter of WM_SYSCOMMAND.
  /// @return False if the command is not from this class.
  bool system_command(UINT id);

  /// Return the place and the font of the window for a view.
  /// @param letter  The letter of the session.
  WindowState state(char letter);
  /// Use the place and the font of a view.
  void use_state(const WindowState& state);

  /// Show the dialog for the settings of the window.
  /// @return True if the settings changed.
  bool setup();

 private:
  void show_parts();
  void use_icon();

  CFrameWnd& frame_;
  TerminalView& view_;
  ToolbarController& toolbar_;
  CStatusBar& status_bar_;
  Profile& profile_;
  std::function<CString()> folder_;
  HMENU menu_ = nullptr;
  HICON icon_ = nullptr;  ///< The icon from the file of the user, or nullptr.
  bool full_screen_ = false;
  bool was_zoomed_ = false;            ///< The window had its largest size before the full screen.
  std::array<int, 4> normal_place_{};  ///< The place of the window before the full screen.
};

}  // namespace openpcomm
