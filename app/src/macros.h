// SPDX-License-Identifier: AGPL-3.0-only
// The macros of a session window: record, play and setup.
#pragma once

#include <afxwin.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/macro.h"
#include "openpcomm/profile.h"
#include "terminal_view.h"

namespace openpcomm {

/// The commands of the menu Assist for macros.
enum class MacroCommand { Record, Pause, Stop, Cancel, Play, Quit, Setup };

/// The macro files in a folder.
class MacroFolder {
 public:
  explicit MacroFolder(CString path) : path_(std::move(path)) {}

  /// Return the names of the files without the extension.
  std::vector<CString> names() const;
  /// Return the path of a macro.
  /// @param name  The name. It can have a path and the extension .mac.
  CString path_of(const CString& name) const;
  /// Return the folder.
  const CString& path() const { return path_; }

 private:
  CString path_;
};

/// Records and plays the macros of one session.
class MacroController : private MacroPlayer::Owner {
 public:
  /// @param window   The window of the session.
  /// @param view     The view, which does the functions of a macro.
  /// @param profile  The settings of the session.
  MacroController(CWnd& window, TerminalView& view, Profile& profile) : window_(window), view_(view), profile_(profile) {}

  /// Select the session. The controller does not own it. A macro and a
  /// record end.
  void set_session(Session* session);
  /// Set the function that gives the folder for the files.
  void set_folder(std::function<CString()> folder) { folder_ = std::move(folder); }
  /// Set the function to call after the state or the session changed.
  void set_change_handler(std::function<void()> handler) { on_change_ = std::move(handler); }

  /// Do a command of the menu.
  void perform(MacroCommand command);
  /// Return true if a command has a function now.
  bool can(MacroCommand command) const;
  /// Return true if the record does not operate.
  bool paused() const { return recorder_ && recorder_->paused(); }
  /// Play a macro. If there is an error, the user sees a message.
  void play(const std::string& name);
  /// Play the macro of the settings after the user connects.
  void connected();

  /// Do the steps of the macro that do not have to wait.
  /// @return True if the session can have output.
  bool run();
  /// Return true if the macro waits for a text from the user.
  bool has_question() const { return player_.question().has_value(); }
  /// Ask the user for the text. Do not call it in run(), because the dialog
  /// has its own message loop.
  void ask();
  /// Add a function to the record before the program does it.
  void record(const Action& action);
  /// Return a line about the macro for the status bar, or an empty text.
  CString status() const;

 private:
  std::optional<std::string> load_macro(const std::string& name) override;
  void do_command(Command command) override;
  bool run_program(const std::string& command) override;

  MacroFolder folder() const { return MacroFolder(folder_()); }
  void start_record();
  void save_record();
  void update();

  CWnd& window_;
  TerminalView& view_;
  Profile& profile_;
  std::function<CString()> folder_;
  std::function<void()> on_change_;
  Session* session_ = nullptr;
  MacroPlayer player_{*this};
  std::optional<MacroRecorder> recorder_;
  CString record_path_;  ///< The file for the record.
};

}  // namespace openpcomm
