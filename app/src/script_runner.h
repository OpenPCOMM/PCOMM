// SPDX-License-Identifier: AGPL-3.0-only
// Runs a script in its own thread. The window of the session stays ready.
#pragma once

#include <afxmt.h>
#include <afxwin.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "openpcomm/script.h"

namespace openpcomm {

/// A script language that does not belong to this program.
class ScriptEngine {
 public:
  virtual ~ScriptEngine() = default;
  /// Run a script until it ends. Call it in the thread of the script.
  /// @return The error for the user, or an empty text.
  virtual std::string run(const Script& script, ScriptHost& host) = 0;
  /// Stop the script. Call it from a different thread.
  virtual void interrupt() = 0;
};

/// The functions that a script runner needs from the program. All of them
/// operate in the thread of the window.
class ScriptOwner : public MacroPlayer::Owner {
 public:
  /// Return the session, or nullptr.
  virtual Session* script_session() = 0;
  /// Do a request of a script.
  virtual ApiReply answer_script(const ApiRequest& request) = 0;
  /// Ask the user for a text.
  virtual std::optional<std::string> ask_script(const std::string& prompt, bool hidden) = 0;
};

/// Runs one script at a time.
class ScriptRunner : private ScriptHost, private ScriptSession {
 public:
  /// @param window   The window. It gives the messages below to the runner.
  /// @param call     The message for call().
  /// @param ended    The message for ended().
  /// @param owner    The program.
  /// @param session  The letter of the session.
  ScriptRunner(CWnd& window, UINT call, UINT ended, ScriptOwner& owner, char session);
  ~ScriptRunner() override;

  /// Start a script.
  /// @param script  The script.
  /// @param name    Its name for the user.
  void start(Script script, std::string name);
  /// Return true while a script operates.
  bool running() const { return thread_ != nullptr; }
  /// Return the name of the script.
  const std::string& name() const { return name_; }
  /// Tell the script to stop. Its end comes later.
  void stop();
  /// Stop the script and wait for its end.
  void finish();

  /// Do a function for the script. The window calls this for the first message.
  /// @param parameter  The parameter LPARAM of the message.
  /// @return The result of the message.
  LRESULT do_call(LPARAM parameter);
  /// Learn that the thread ends. The window calls this for the second message.
  /// @return The error for the user, or an empty text.
  std::string ended();

 private:
  bool in_window(const std::function<void()>& use);
  void run();
  static UINT start_thread(void* runner);

  // The functions for all objects.
  std::optional<Bytes> call(const Bytes& request) override;
  void sleep(std::chrono::milliseconds time) override;
  Clock::time_point now() override { return Clock::now(); }
  bool stopped() override { return stopped_; }
  std::uint64_t new_client() override;
  ScriptSession* own_session() override { return this; }
  bool permits_files() override;

  // The functions for the session of the script.
  char letter() const override { return letter_; }
  bool with_session(const std::function<void(Session&)>& use) override;
  MacroPlayer::Owner& macro_owner() override { return owner_; }
  void show_message(const std::string& text) override;
  std::optional<std::string> ask(const std::string& prompt, bool hidden) override;

  CWnd& window_;
  HWND handle_ = nullptr;  ///< The window, for the thread of the script.
  UINT call_message_;
  UINT ended_message_;
  ScriptOwner& owner_;
  char letter_;
  std::string name_;
  Script script_;
  std::unique_ptr<ScriptEngine> engine_;
  std::string error_;
  CWinThread* thread_ = nullptr;
  CEvent stop_event_{FALSE, TRUE};
  std::atomic<bool> stopped_ = false;
  std::optional<bool> permits_files_;  ///< The answer of the user.
};

}  // namespace openpcomm
