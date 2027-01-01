// SPDX-License-Identifier: AGPL-3.0-only
// The objects that a script uses. They do not know the language of the
// script: an adapter for each language calls their members.
#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "openpcomm/macro.h"
#include "openpcomm/session.h"

namespace openpcomm {

class ScriptObject;

/// A value of a script. std::monostate is no value, or an argument that the
/// script does not give.
using ScriptValue = std::variant<std::monostate, bool, int, double, std::string, std::shared_ptr<ScriptObject>>;

/// The arguments of a member.
struct ScriptCall {
  std::vector<ScriptValue> arguments;
  /// The numbers of the arguments that the member changed.
  std::vector<std::size_t> outputs;

  /// Return true if the script gives an argument.
  bool has(std::size_t index) const {
    return index < arguments.size() && !std::holds_alternative<std::monostate>(arguments[index]);
  }
  /// Return an argument as a number.
  /// @param fallback  The value if the script does not give a number.
  int number(std::size_t index, int fallback = 0) const;
  /// Return an argument as text.
  std::string text(std::size_t index) const;
  /// Return an argument as a logical value. The default is false.
  bool flag(std::size_t index) const { return number(index) != 0; }
};

/// The result of a member.
struct ScriptResult {
  ScriptValue value = {};
  std::string error = {};  ///< The cause for the user if the script must stop.
};

/// A property or a method of an object.
struct ScriptMember {
  std::string_view name;
  bool is_property = false;
  ScriptResult (*use)(ScriptObject& self, ScriptCall& call) = nullptr;
};

/// The base class of each object.
class ScriptObject {
 public:
  virtual ~ScriptObject() = default;
  /// Return all members. Their order does not change.
  virtual std::span<const ScriptMember> members() const = 0;
  /// Find a member. The case of the name has no effect.
  /// @return Its number, or no value.
  std::optional<std::size_t> find(std::string_view name) const;
};

/// The program, as a script sees it. A script can operate in its own thread.
class ScriptHost {
 public:
  using Clock = Session::Clock;

  virtual ~ScriptHost() = default;
  /// Use the session in the thread of its window.
  /// @return False if the script must stop. Then the function did not operate.
  virtual bool with_session(const std::function<void(Session&)>& use) = 0;
  /// Wait for a short time.
  /// @return False if the script must stop.
  virtual bool sleep(std::chrono::milliseconds time) = 0;
  /// Return true if the script must stop.
  virtual bool stopped() const = 0;
  /// Return the time.
  virtual Clock::time_point now() const { return Clock::now(); }
  /// Return the short name of the session, for example A.
  virtual std::string session_name() const = 0;
  /// Return the functions for the macros that the script plays. The player
  /// calls them in with_session().
  virtual MacroPlayer::Owner& macro_owner() = 0;
  /// Connect to the host, or end the connection.
  virtual bool set_connected(bool connected) = 0;
  /// Show a message and wait until the user closes it.
  virtual void show_message(const std::string& text) = 0;
  /// Ask the user for a text.
  /// @param prompt  The question.
  /// @param hidden  True for a password.
  /// @return No value if the user does not want to answer.
  virtual std::optional<std::string> ask(const std::string& prompt, bool hidden) = 0;
};

/// Return the object with the global names of a script.
/// @param host  The program. It must live longer than the object.
std::shared_ptr<ScriptObject> make_script_globals(ScriptHost& host);

/// A script file. It has two sections: one for the header and one for the
/// source.
struct Script {
  std::string language;     ///< In capital letters, for example VBSCRIPT or LUA.
  std::string description;  ///< The text for the user.
  std::string source;       ///< In UTF-8.
  int first_line = 1;       ///< The number of the line in the file where the source starts.

  /// Read a file.
  static Script read(const std::string& bytes);

  /// Return a line for the source that does an action.
  std::string line_of(const Action& action) const;
};

/// Run a Lua script until it ends.
/// @param script  The script.
/// @param host    The program.
/// @return The error for the user, or an empty text.
std::string run_lua(const Script& script, ScriptHost& host);

}  // namespace openpcomm
