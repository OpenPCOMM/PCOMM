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

#include "openpcomm/api_client.h"
#include "openpcomm/macro.h"
#include "openpcomm/session.h"

namespace openpcomm {

class ScriptObject;

/// A value of a script. std::monostate is no value, or an argument that the
/// script does not give. A null pointer is no object.
using ScriptValue = std::variant<std::monostate, bool, int, double, std::string, std::shared_ptr<ScriptObject>>;

/// The arguments of a member.
struct ScriptCall {
  std::vector<ScriptValue> arguments;
  /// The numbers of the arguments that the member changed.
  std::vector<std::size_t> outputs = {};
  bool assigns = false;  ///< The script writes the first argument to a property.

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
  /// The names of the parameters. An optional one is in brackets, and one
  /// that the member changes has the character & before it.
  std::string_view parameters = {};
  bool is_property = false;
  bool is_writable = false;
  ScriptResult (*use)(ScriptObject& self, ScriptCall& call) = nullptr;

  /// Return the names of the parameters without the other characters.
  std::vector<std::string_view> parameter_names() const;
};

/// A type of event of an object.
struct ScriptEventType {
  std::string_view name;
  std::string_view parameters = {};  ///< Their types and names, as in an IDL file.

  /// Return true if the program can change an argument. This is always a
  /// logical value.
  bool changes(std::size_t index) const;
};

/// An event of an object.
struct ScriptEvent {
  std::string_view name;
  ScriptCall call = {};
};

/// The base class of each object.
class ScriptObject {
 public:
  virtual ~ScriptObject() = default;
  /// Return the name of the class, for example autECLPS.
  virtual std::string_view name() const = 0;
  /// Return all members. Their order does not change. The member Item of a
  /// list returns an element.
  virtual std::span<const ScriptMember> members() const = 0;
  /// Return all types of events. Their order does not change.
  virtual std::span<const ScriptEventType> events() const { return {}; }
  /// Look for events. The program calls this again and again, and it can use
  /// its own thread.
  /// @param fire  Gives an event to the script. It can change the arguments.
  virtual void poll(const std::function<void(ScriptEvent&)>& fire) { static_cast<void>(fire); }
  /// Find a member. The case of the name has no effect.
  /// @return Its number, or no value.
  std::optional<std::size_t> find(std::string_view name) const;
};

/// The session that plays a script.
class ScriptSession {
 public:
  virtual ~ScriptSession() = default;
  /// Return the letter of the session.
  virtual char letter() const = 0;
  /// Use the session in the thread of its window.
  /// @return False if the script must stop. Then the function did not operate.
  virtual bool with_session(const std::function<void(Session&)>& use) = 0;
  /// Return the functions for the macros that the script plays. The player
  /// calls them in with_session().
  virtual MacroPlayer::Owner& macro_owner() = 0;
  /// Show a message and wait until the user closes it.
  virtual void show_message(const std::string& text) = 0;
  /// Ask the user for a text.
  /// @param prompt  The question.
  /// @param hidden  True for a password.
  /// @return No value if the user does not want to answer.
  virtual std::optional<std::string> ask(const std::string& prompt, bool hidden) = 0;
};

/// The program, as the objects see it. Each object can operate in a different
/// thread. The function stopped() tells an object that the script must stop.
class ScriptHost : public ApiTransport {
 public:
  /// Return a new number for ApiRequest::client.
  virtual std::uint64_t new_client() = 0;
  /// Return the session that plays the script, or a null pointer if a
  /// different program uses the objects.
  virtual ScriptSession* own_session() { return nullptr; }
  /// Return true if the script can read and write files of the user.
  virtual bool permits_files() { return true; }
};

/// The names of the classes that make_script_object() knows.
std::span<const std::string_view> script_class_names();
/// Make an object.
/// @param host  The program. It must live longer than the object.
/// @param name  The name, for example PCOMM.autECLPS or autECLPS.
/// @return A null pointer if there is no such class.
std::shared_ptr<ScriptObject> make_script_object(ScriptHost& host, std::string_view name);

/// The numbers that Windows uses for a class and for its parts.
enum class ScriptId { Class, Members, Events };
/// Return a number as text, for example {e36b1900-c2ac-41e5-ac5d-8d4d27b8bdff}.
/// @param name  A name of script_class_names(), or an empty text for the
///              library of the types.
std::string script_id(std::string_view name, ScriptId id);
/// Return the description of all classes for the compiler of type libraries.
std::string make_idl();

/// Return the object with the global names of a script.
/// @param host  The program. It must live longer than the object, and it must
///              have a session.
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
/// @param host    The program. It must have a session.
/// @return The error for the user, or an empty text.
std::string run_lua(const Script& script, ScriptHost& host);

}  // namespace openpcomm
