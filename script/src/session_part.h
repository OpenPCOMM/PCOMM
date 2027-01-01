// SPDX-License-Identifier: AGPL-3.0-only
// The parts that all objects of the Host Access Class Library have. The names
// of the objects and of their members are from its public manual.
#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "openpcomm/host_access.h"
#include "openpcomm/script.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

/// Makes a member from a function of an object. An exception of the function
/// becomes the error of the script.
/// @tparam kFunction  The function.
template <auto kFunction>
struct Member;
template <typename Object, ScriptValue (Object::*kFunction)(ScriptCall&)>
struct Member<kFunction> {
  static ScriptResult use(ScriptObject& self, ScriptCall& call) {
    try {
      return {(static_cast<Object&>(self).*kFunction)(call)};
    } catch (const HostAccessError& error) {
      return {{}, error.what()};
    }
  }
};
template <auto kFunction>
constexpr ScriptMember method(std::string_view name, std::string_view parameters = {}) {
  return {name, parameters, false, false, &Member<kFunction>::use};
}
template <auto kFunction>
constexpr ScriptMember property(std::string_view name) {
  return {name, {}, true, false, &Member<kFunction>::use};
}
/// A property that a script can change.
template <auto kFunction>
constexpr ScriptMember writable(std::string_view name) {
  return {name, {}, true, true, &Member<kFunction>::use};
}

/// Return the characters of UTF-8 text.
std::u32string characters_of(std::string_view text);
/// Return characters as UTF-8.
std::string to_text(std::u32string_view characters);
/// Return a position for a row and a column that start with 1.
/// @return No value if they are not on the screen.
std::optional<int> position_of(const ApiView& view, int row, int column);
/// Return the error for a place that is not on the screen.
inline HostAccessError bad_place() { return HostAccessError(ApiResult::BadPosition); }

/// The connection of some objects to one session. The objects of a session
/// share it.
struct ScriptLink : HostLink {
  /// @param letter  The session, or 0 to select it later.
  explicit ScriptLink(ScriptHost& program, char letter = 0)
      : HostLink(program, program.new_client(), letter), host(program) {}

  /// Return the session of the script if this link uses it, or a null pointer.
  ScriptSession* own() {
    ScriptSession* const session = host.own_session();
    return session != nullptr && session->letter() == letter() ? session : nullptr;
  }

  ScriptHost& host;
};

/// A type of event that an object can send.
struct WatchKind {
  std::string_view event;  ///< The names of the events.
  std::string_view error;
  std::string_view stop;
  ApiWatch watch;
  bool gives_changes = false;  ///< The event has the ApiChange values.
};

/// Return the event that an object sends when it stops to send a type.
constexpr ScriptEventType stop_event(std::string_view name) { return {name, "long Reason"}; }
inline constexpr ScriptEventType kCommunicationEvent = {"NotifyCommEvent", "VARIANT_BOOL Connected"};

/// The members that all objects of a session have.
class SessionPart : public ScriptObject {
 public:
  explicit SessionPart(std::shared_ptr<ScriptLink> link) : link_(std::move(link)) {}

  std::span<const ScriptEventType> events() const override;
  void poll(const std::function<void(ScriptEvent&)>& fire) override;

  /// Return the screen.
  ApiView view() { return link_->view(); }

 protected:
  /// The watch for the connection to the host.
  static const WatchKind kCommunication;

  /// Return a list with the members of this class and of a derived class.
  static std::vector<ScriptMember> with_base(std::initializer_list<ScriptMember> own);
  /// Return the members for the events of the connection to the host.
  static std::vector<ScriptMember> with_events(std::vector<ScriptMember> list);

  /// Start to send a type of event.
  /// @param changes  The changes to look at.
  void start_watch(const WatchKind& kind, int changes);
  /// Stop it.
  void stop_watch(const WatchKind& kind);

  /// Wait for a condition.
  /// @param call       The arguments.
  /// @param timeout    The number of the argument with the time in
  ///                   milliseconds. Without it, there is no limit.
  /// @param input      The number of the argument that is true to wait also
  ///                   until the keyboard is not locked, or -1.
  /// @param condition  Looks at the screen.
  /// @return True, or false if the time ended.
  ScriptValue wait(const ScriptCall& call, std::size_t timeout, int input, const HostLink::Condition& condition);
  ScriptValue cancel_waits(ScriptCall&);

  std::shared_ptr<ScriptLink> link_;

 private:
  /// A type of event that the object sends.
  struct Watching {
    const WatchKind* kind;
    std::shared_ptr<HostWatch> watch;  ///< A null pointer after the end.
  };
  static ScriptEvent make_event(const WatchKind& kind, const HostWatch::Event& event);

  ScriptValue select_name(ScriptCall& call);
  ScriptValue select_handle(ScriptCall& call);
  ScriptValue start(ScriptCall&);
  ScriptValue stop(ScriptCall&);
  ScriptValue name_of_session(ScriptCall&);
  ScriptValue handle(ScriptCall&);
  ScriptValue type(ScriptCall&);
  ScriptValue code_page(ScriptCall&);
  ScriptValue started(ScriptCall&);
  ScriptValue permitted(ScriptCall&);
  ScriptValue connected(ScriptCall&);
  ScriptValue ready(ScriptCall&);
  ScriptValue watch_communication(ScriptCall&);
  ScriptValue end_communication(ScriptCall&);
  bool is_permitted(const ApiSession& session) { return session.permitted || link_->own() != nullptr; }

  std::mutex mutex_;  ///< For the list. The events come from a different thread.
  std::vector<Watching> watches_;
};

// The functions that make the objects. The links of the objects can be
// without a session.
std::shared_ptr<ScriptObject> make_presentation_space(std::shared_ptr<ScriptLink> link);
std::shared_ptr<ScriptObject> make_information_area(std::shared_ptr<ScriptLink> link);
std::shared_ptr<ScriptObject> make_screen_description();
std::shared_ptr<ScriptObject> make_screen_recognition();

/// Play a macro in a session and wait for its end.
void play_macro(ScriptLink& link, const std::string& name);
/// Do the keys of a text in a session.
void send_keys(ScriptLink& link, const std::string& text);

}  // namespace openpcomm
