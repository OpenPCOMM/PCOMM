// SPDX-License-Identifier: AGPL-3.0-only
// The functions of the mouse in a session: the keypad, the buttons, the
// hotspots and the light pen.
#pragma once

#include <afxwin.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "button_grid.h"
#include "openpcomm/hotspot.h"
#include "openpcomm/mouse_map.h"
#include "openpcomm/profile.h"
#include "terminal_view.h"

namespace openpcomm {

/// Read a keypad file.
/// @param profile  The settings of the session.
/// @param folder   The folder for a file without a path.
/// @param error    Gets a text for the user if there is an error.
/// @return The keypad, or the standard one.
Keypad load_keypad(const Profile& profile, const CString& folder, CString& error);
/// Read a mouse file. The parameters are the same as for load_keypad().
MouseMap load_mouse(const Profile& profile, const CString& folder, CString& error);

/// Does the functions of the mouse in one session.
class PointerController {
 public:
  /// @param window   The window of the session.
  /// @param view     The view.
  /// @param profile  The settings of the session.
  PointerController(CWnd& window, TerminalView& view, Profile& profile);

  /// Set the function that gives the folder for files without a path.
  void set_folder(std::function<CString()> folder) { folder_ = std::move(folder); }
  /// Set the function that shows a text for a short time.
  void set_text_handler(std::function<void(const CString&)> handler) { show_text_ = std::move(handler); }
  /// Select the session, or nullptr.
  void set_session(Session* session) { session_ = session; }
  /// Use the files and the hotspots of the settings.
  void use_settings();

  /// Show the keypad, or close it.
  void toggle_keypad();
  /// Return true if the keypad shows.
  bool has_keypad() const { return keypad_.is_open(); }
  /// Show the setup of the keypad.
  void keypad_setup();
  /// Show the setup of the mouse.
  void mouse_setup();
  /// Show the setup of the hotspots.
  void hotspots_setup();

 private:
  bool click(const MouseClick& click, int position);
  bool click_hotspot(const MouseClick& click, int position);
  std::vector<CellRun> shown_hotspots();
  void do_hotspot(const Hotspot& spot, int position);
  void show_error(const CString& error);

  CWnd& window_;
  TerminalView& view_;
  Profile& profile_;
  Session* session_ = nullptr;
  std::function<CString()> folder_;
  std::function<void(const CString&)> show_text_;
  MouseMap mouse_;
  std::vector<std::string> macros_;  ///< The names of the macros, for the hotspots.
  KeypadWindow keypad_;
};

}  // namespace openpcomm
