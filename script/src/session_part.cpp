// SPDX-License-Identifier: AGPL-3.0-only
#include "session_part.h"

#include <algorithm>
#include <array>

namespace openpcomm {

std::u32string characters_of(std::string_view text) {
  std::u32string out;
  while (!text.empty()) {
    out += take_utf8(text);
  }
  return out;
}

std::string to_text(std::u32string_view characters) {
  std::string out;
  for (const char32_t c : characters) {
    append_utf8(out, c);
  }
  return out;
}

std::optional<int> position_of(const ApiView& view, int row, int column) {
  const bool good = row >= 1 && row <= view.rows() && column >= 1 && column <= view.columns();
  return good ? std::optional((row - 1) * view.columns() + column - 1) : std::nullopt;
}

// ---------------------------------------------------------------------------
// The members

std::vector<ScriptMember> SessionPart::with_base(std::initializer_list<ScriptMember> own) {
  std::vector<ScriptMember> out = {
      method<&SessionPart::select_name>("SetConnectionByName", "Name"),
      method<&SessionPart::select_handle>("SetConnectionByHandle", "Handle"),
      method<&SessionPart::start>("StartCommunication"),
      method<&SessionPart::stop>("StopCommunication"),
      property<&SessionPart::name_of_session>("Name"),
      property<&SessionPart::handle>("Handle"),
      property<&SessionPart::type>("ConnType"),
      property<&SessionPart::code_page>("CodePage"),
      property<&SessionPart::started>("Started"),
      property<&SessionPart::permitted>("APIEnabled"),
      property<&SessionPart::connected>("CommStarted"),
      property<&SessionPart::ready>("Ready"),
  };
  out.insert(out.end(), own);
  return out;
}

std::vector<ScriptMember> SessionPart::with_events(std::vector<ScriptMember> list) {
  list.push_back(method<&SessionPart::watch_communication>("RegisterCommEvent"));
  list.push_back(method<&SessionPart::end_communication>("UnregisterCommEvent"));
  return list;
}

ScriptValue SessionPart::select_name(ScriptCall& call) {
  const std::string name = call.text(0);
  if (name.size() != 1) {
    throw HostAccessError(ApiResult::BadParameter, "The name of a session is one letter.");
  }
  link_->select(static_cast<char>(name[0] >= 'a' && name[0] <= 'z' ? name[0] - 32 : name[0]));
  return {};
}
ScriptValue SessionPart::select_handle(ScriptCall& call) {
  const int letter = call.number(0);
  if (letter <= 0 || letter > 0x7f) {
    throw HostAccessError(ApiResult::NoSession);
  }
  link_->select(static_cast<char>(letter));
  return {};
}
ScriptValue SessionPart::start(ScriptCall&) { return link_->connect(true), ScriptValue(); }
ScriptValue SessionPart::stop(ScriptCall&) { return link_->connect(false), ScriptValue(); }

ScriptValue SessionPart::name_of_session(ScriptCall&) { return std::string(1, link_->session().letter); }
ScriptValue SessionPart::handle(ScriptCall&) { return static_cast<int>(link_->session().letter); }
ScriptValue SessionPart::type(ScriptCall&) { return std::string(connection_type(link_->session().type)); }
ScriptValue SessionPart::code_page(ScriptCall&) { return link_->session().code_page; }
ScriptValue SessionPart::started(ScriptCall&) { return link_->session().letter != 0 && link_->is_active(); }
ScriptValue SessionPart::permitted(ScriptCall&) { return is_permitted(link_->session()); }
ScriptValue SessionPart::connected(ScriptCall&) { return link_->session().connected; }
ScriptValue SessionPart::ready(ScriptCall&) {
  const ApiSession session = link_->session();
  return session.connected && is_permitted(session);
}

ScriptValue SessionPart::wait(const ScriptCall& call, std::size_t timeout, int input,
                              const HostLink::Condition& condition) {
  const int time = call.number(timeout, -1);
  const auto limit = time < 0 ? HostLink::Time() : std::chrono::milliseconds(time);
  const bool found = link_->wait(condition, limit, input >= 0 && call.flag(static_cast<std::size_t>(input)));
  if (link_->host.stopped()) {
    throw HostAccessError(ApiResult::Failed, "The script stopped.");
  }
  return found;
}
ScriptValue SessionPart::cancel_waits(ScriptCall&) { return link_->cancel_waits(), ScriptValue(); }

// ---------------------------------------------------------------------------
// The events

const WatchKind SessionPart::kCommunication = {"NotifyCommEvent", "NotifyCommError", "NotifyCommStop",
                                               ApiWatch::Communication};

std::span<const ScriptEventType> SessionPart::events() const {
  static constexpr ScriptEventType kNames[] = {kCommunicationEvent, {"NotifyCommError"}, stop_event("NotifyCommStop")};
  return kNames;
}

ScriptValue SessionPart::watch_communication(ScriptCall&) {
  return start_watch(kCommunication, kConnected | kDisconnected), ScriptValue();
}
ScriptValue SessionPart::end_communication(ScriptCall&) { return stop_watch(kCommunication), ScriptValue(); }

void SessionPart::start_watch(const WatchKind& kind, int changes) {
  static_cast<void>(link_->session());  // This gives an error if there is no session.
  auto watch = std::make_shared<HostWatch>(link_->host, link_->host.new_client(), link_->letter(), kind.watch, changes);
  const std::lock_guard lock(mutex_);
  std::erase_if(watches_, [&kind](const Watching& item) { return item.kind == &kind; });
  watches_.push_back({&kind, std::move(watch)});
}

void SessionPart::stop_watch(const WatchKind& kind) {
  const std::lock_guard lock(mutex_);
  for (Watching& item : watches_) {
    if (item.kind == &kind) {
      item.watch = nullptr;  // The next poll() sends the event for the end.
    }
  }
}

/// Make an event for the script.
ScriptEvent SessionPart::make_event(const WatchKind& kind, const HostWatch::Event& event) {
  ScriptEvent out{kind.event};
  auto& arguments = out.call.arguments;
  if (kind.watch == ApiWatch::Keys) {
    // The type is a name of a key or a character. The script can change the
    // last argument, and then the session does not do the key.
    arguments = {std::string((event.key & kApiKey) != 0 ? "M" : "A"), host_key_name(event.key), true};
  } else if (kind.watch == ApiWatch::Communication) {
    arguments = {(event.changes & kConnected) != 0};
  } else if (kind.gives_changes) {
    arguments = {event.changes & (kScreenChange | kAreaChange)};
  }
  return out;
}

void SessionPart::poll(const std::function<void(ScriptEvent&)>& fire) {
  // The script can start and stop a watch in an event, thus this function
  // does not keep the lock.
  const std::vector<Watching> now = [this] {
    const std::lock_guard lock(mutex_);
    return watches_;
  }();
  for (const Watching& item : now) {
    while (const auto event = item.watch ? item.watch->next() : std::nullopt) {
      ScriptEvent out = make_event(*item.kind, *event);
      fire(out);
      if (item.kind->watch == ApiWatch::Keys && out.call.flag(2)) {
        item.watch->pass(*event);
      }
    }
    if (!item.watch || item.watch->ended()) {
      {
        const std::lock_guard lock(mutex_);
        std::erase_if(watches_, [&](const Watching& other) { return other.kind == item.kind && (!other.watch || other.watch == item.watch); });
      }
      ScriptEvent out{item.kind->stop, {{0}, {}, false}};
      fire(out);
    }
  }
}

// ---------------------------------------------------------------------------
// Macros

/// Play a macro in the session of the script until it ends. The macro can
/// ask the user for a text.
/// @param start  Starts the player. It returns false if there is an error.
static void play_here(ScriptLink& link, ScriptSession& own, const std::function<bool(MacroPlayer&, Session&)>& start) {
  const HostAccessError stopped(ApiResult::Failed, "The script stopped.");
  const auto use = [&](const std::function<void(Session&)>& function) {
    if (!own.with_session(function)) {
      throw stopped;
    }
  };
  MacroPlayer player(own.macro_owner());
  bool good = false;
  use([&](Session& session) { good = start(player, session); });
  while (good) {
    use([&](Session& session) { player.run(session, link.host.now()); });
    if (const auto question = player.question()) {
      const auto answer = own.ask("The macro needs a text for this field.", question->hidden);
      if (!answer) {
        throw stopped;
      }
      player.answer(*answer);
    } else if (!player.playing()) {
      break;
    } else {
      link.host.sleep(ApiClient::kPause);
    }
  }
  if (!player.error().empty()) {
    throw HostAccessError(ApiResult::Failed, player.error());
  }
}

void play_macro(ScriptLink& link, const std::string& name) {
  if (ScriptSession* const own = link.own()) {
    play_here(link, *own, [&](MacroPlayer& player, Session& session) { return player.start(name, session); });
  } else {
    link.play(name);
  }
}

void send_keys(ScriptLink& link, const std::string& text) {
  if (ScriptSession* const own = link.own()) {
    play_here(link, *own, [&](MacroPlayer& player, Session&) { return player.start_keys(text); });
  } else {
    link.send_keys(text);
  }
}

}  // namespace openpcomm
