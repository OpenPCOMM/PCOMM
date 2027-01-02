// SPDX-License-Identifier: AGPL-3.0-only
// Macro files: the steps, and a player that does them in a session.
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "openpcomm/action.h"
#include "openpcomm/session.h"

namespace openpcomm {

/// Waits for a time or for the host.
struct WaitStep {
  /// What the step looks at.
  enum class Subject : std::uint8_t {
    Nothing,      ///< Only the time.
    Application,  ///< The host sent a screen.
    System,       ///< The same as Input.
    Transition,   ///< The host answered the last request.
    Input,        ///< The keyboard is not locked.
    Cursor,       ///< The place of the cursor.
    Text,         ///< Text on the screen.
    Attribute,    ///< The place of a field attribute.
    Prompt,       ///< Text in the row of the cursor, directly before it.
  };
  Subject subject = Subject::Nothing;
  bool inverse = false;  ///< Wait while the condition is true, and not until it is.
  std::optional<std::chrono::milliseconds> time = {};  ///< The longest time. No value is no limit.
  int row = 0;     ///< The place on the screen, from 1. 0 is each place.
  int column = 0;
  std::string text = {};
  bool operator==(const WaitStep&) const = default;
};
/// Continues at a label.
struct GotoStep {
  std::string label;
  bool operator==(const GotoStep&) const = default;
};
/// Starts a program on this computer.
struct RunStep {
  std::string command;
  bool operator==(const RunStep&) const = default;
};
/// Asks the user for a text and types it.
struct AskStep {
  bool hidden = false;  ///< True for a password.
  bool operator==(const AskStep&) const = default;
};
/// Selects the application for express logon.
struct ExpressStep {
  std::string application;
  bool operator==(const ExpressStep&) const = default;
};

/// One step of a macro.
struct MacroStep {
  int line = 0;  ///< The line in the file, from 1.
  std::variant<Action, WaitStep, GotoStep, RunStep, AskStep, ExpressStep> what;
};

/// A macro in memory.
class Macro {
 public:
  /// Read a macro file.
  /// @param bytes     The content of the file.
  /// @param controls  True for a VT session. Refer to parse_action().
  static Macro read(const std::string& bytes, bool controls);
  /// Make a macro from text with the names of keys in brackets, for example
  /// user[tab]. Two brackets [[ are one bracket.
  static Macro from_keys(std::string_view text);
  /// Return the text of a macro file in UTF-8, for an editor.
  static std::string text_of(const std::string& bytes);

  /// Return the text about the macro for the user.
  const std::string& description() const { return description_; }
  /// Return the steps.
  const std::vector<MacroStep>& steps() const { return steps_; }
  /// Return the first error for the user, or an empty text. Do not play a
  /// macro that has an error.
  const std::string& error() const { return error_; }
  /// Return the number of the step after a label. The label must be in the
  /// macro.
  std::size_t after_label(const std::string& name) const;

 private:
  /// A label and the number of the step after it.
  struct Label {
    std::string name;
    std::size_t step = 0;
  };
  const Label* find(const std::string& name) const;
  bool read_brackets(std::string_view name, int number);
  void read_line(std::string_view line, int number, bool controls);

  std::string description_;
  std::vector<MacroStep> steps_;
  std::vector<Label> labels_;
  std::string error_;
};

/// Return true if the content of a macro file is a script.
bool is_script(const std::string& bytes);

/// Plays a macro in a session. No function waits: the owner calls run()
/// again after data from the host, and some times each second.
class MacroPlayer {
 public:
  using Clock = Session::Clock;

  /// The functions of the program that a macro uses.
  class Owner {
   public:
    virtual ~Owner() = default;
    /// Read a macro file.
    /// @param name  The name from the macro.
    /// @return No value if there is no such file.
    virtual std::optional<std::string> load_macro(const std::string& name) = 0;
    /// Do a function of the program.
    virtual void do_command(Command command) = 0;
    /// Start a program on this computer.
    /// @return False to stop the macro.
    virtual bool run_program(const std::string& command) = 0;
  };

  /// @param owner  The program. It must live longer than the player.
  explicit MacroPlayer(Owner& owner) : owner_(owner) {}

  /// Start a macro. The one that plays now stops.
  /// @param name     The name of the file.
  /// @param session  The session.
  /// @return False if there is an error. Refer to error().
  bool start(const std::string& name, Session& session);
  /// Start a macro from its content.
  /// @param name  The name for the user.
  /// @param text  The content of a macro file.
  /// @return False if there is an error.
  bool start_text(const std::string& name, const std::string& text, Session& session);
  /// Start the keys of a text. Refer to Macro::from_keys().
  /// @return False if there is an error.
  bool start_keys(std::string_view text);
  /// Stop the macro.
  void stop();
  /// Do the steps that do not have to wait.
  /// @param now  The time.
  void run(Session& session, Clock::time_point now);

  /// Return true if a macro plays.
  bool playing() const { return !frames_.empty(); }
  /// Return the question for the user, if the macro waits for the answer.
  std::optional<AskStep> question() const { return question_; }
  /// Type the answer, then continue.
  void answer(const std::string& text);
  /// Return the name of the macro that plays or that stopped.
  const std::string& name() const { return name_; }
  /// Return the reason why the last macro stopped, or an empty text.
  const std::string& error() const { return error_; }

 private:
  /// A macro that plays. It continues after the macro that it started.
  struct Frame {
    std::string name;
    Macro macro;
    std::size_t next = 0;
  };
  /// The result of one step.
  enum class Result : std::uint8_t { Done, Wait, Stopped };

  bool open(const std::string& name, Session& session);
  bool open_text(const std::string& name, const std::string& text, Session& session);
  void fail(const std::string& reason);
  Result step(Session& session, Clock::time_point now);
  Result wait(const WaitStep& step, const Session& session, Clock::time_point now);
  Result act(const Action& action, Session& session);
  Result type(const std::string& text, Session& session);
  std::optional<Result> not_ready(const Session& session);

  Owner& owner_;
  std::vector<Frame> frames_;
  std::string name_;
  std::string error_;
  std::optional<AskStep> question_;
  std::optional<std::string> answer_;
  std::optional<Clock::time_point> wait_start_;  ///< The start of the wait step that operates now.
  std::size_t typed_ = 0;  ///< The bytes of the text step that the session has.
};

/// Makes a macro from the input of the user.
class MacroRecorder : public SessionListener {
 public:
  /// @param description          The text about the macro.
  /// @param express_application  The host application for express logon, or
  ///                             an empty text. With it, the macro has no
  ///                             user name.
  explicit MacroRecorder(const std::string& description, std::string express_application = {});

  /// Stop or continue the record.
  void pause(bool paused, const Session& session);
  /// Return true while the record does not operate.
  bool paused() const { return paused_; }
  /// Add a function of the program, or a macro.
  void add(const Action& action, const Session& session);
  /// End the record.
  /// @return The content of the macro file.
  std::string finish(const Session& session);

  void before_key(const Session& session, Key key) override;
  void before_type(const Session& session, char32_t character) override;
  void after_input(const Session& session) override;
  void after_mouse(const Session& session, int old_cursor) override;

 private:
  /// The cause for wait steps before the next input.
  enum class Wait : std::uint8_t { None, Start, Answer };

  void write(const std::string& line) { lines_.push_back(line); }
  void start_step(const Session& session, int cursor);
  void end_text(const Session& session);

  std::vector<std::string> lines_;
  std::u32string text_;      ///< The characters that are not in a line yet.
  bool secret_ = false;      ///< The characters are for a hidden field.
  bool corrected_ = false;   ///< The user removed a character of text_.
  Wait wait_ = Wait::Start;
  bool paused_ = false;
  std::string express_;
  std::size_t user_line_ = 0;  ///< The line with the user name on this screen, or 0.
};

}  // namespace openpcomm
