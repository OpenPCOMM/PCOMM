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
#include "script_runner.h"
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
class MacroController : private ScriptOwner {
 public:
  /// @param window   The window of the session.
  /// @param view     The view, which does the functions of a macro.
  /// @param profile  The settings of the session.
  /// @param letter   The letter of the session.
  MacroController(CWnd& window, TerminalView& view, Profile& profile, char letter)
      : window_(window), view_(view), profile_(profile), script_(window, kCallMessage, kEndedMessage, *this, letter) {}

  /// The messages of a script to the window. The window gives the first one to
  /// script_call() and the second one to script_ended().
  static constexpr UINT kCallMessage = WM_APP + 10, kEndedMessage = WM_APP + 11;
  /// Do a function for a script.
  LRESULT script_call(LPARAM parameter) { return script_.do_call(parameter); }
  /// Learn that a script ended.
  void script_ended();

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
  /// Return true if a macro or a script plays.
  bool playing() const { return player_.playing() || script_.running(); }
  /// Return true if the record does not operate.
  bool paused() const { return recorder_ && recorder_->paused(); }
  /// Play a macro. If there is an error, the user sees a message.
  void play(const std::string& name);
  /// Play the content of a macro for a program. The user gets no message about
  /// an error. Refer to failed().
  /// @return False if there is an error.
  bool play_text(const std::string& text);
  /// Return true if the last macro stopped because of an error.
  bool failed() const { return !player_.playing() && !player_.error().empty(); }
  /// Return true if there is a macro with a name.
  bool has(const std::string& name) { return session_ != nullptr && load_macro(name).has_value(); }
  /// Play the macro of the settings after the user connects.
  /// @param macro  The macro to play. If it is empty, the one of the profile
  ///               starts.
  void connected(const std::string& macro = {});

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

  Session* script_session() override { return session_; }
  ApiReply answer_script(const ApiRequest& request) override;
  std::optional<std::string> ask_script(const std::string& prompt, bool hidden) override;

  bool permits(const Script& script, const CString& name);
  std::optional<std::string> ask_text(const CString& prompt, bool hidden);
  MacroFolder folder() const { return MacroFolder(folder_()); }
  void show_error();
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
  ScriptRunner script_;
  std::vector<std::string> permitted_;  ///< The sources of the scripts that the user permitted.
  bool quiet_ = false;  ///< A program plays the macro, thus the user gets no message.
  std::optional<MacroRecorder> recorder_;
  CString record_path_;  ///< The file for the record.
};

}  // namespace openpcomm
