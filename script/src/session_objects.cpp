// SPDX-License-Identifier: AGPL-3.0-only
// The objects for the sessions: the list, the manager, the file transfer and
// the window. Also the global names of a script.
#include <algorithm>
#include <array>

#include "openpcomm/ascii.h"
#include "session_part.h"

namespace openpcomm {

namespace {

using ObjectPointer = std::shared_ptr<ScriptObject>;

/// Give an error if the script cannot use the files of the user.
void check_files(ScriptHost& host) {
  if (!host.permits_files()) {
    throw HostAccessError(ApiResult::Failed, "The user does not permit this script to use files.");
  }
}

// ---------------------------------------------------------------------------
// The file transfer

class FileTransfer : public SessionPart {
 public:
  using SessionPart::SessionPart;

  std::string_view name() const override { return "autECLXfer"; }
  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_events(with_base({
        method<&FileTransfer::move<true>>("SendFile", "LocalFile, HostFile, [Options]"),
        method<&FileTransfer::move<false>>("ReceiveFile", "LocalFile, HostFile, [Options]"),
    }));
    return list;
  }

 private:
  /// Move a file. The arguments are the two names and the options. The
  /// result is the code of EHLLAPI, for example 3 for a good transfer.
  template <bool kSend>
  ScriptValue move(ScriptCall& call) {
    check_files(link_->host);
    return link_->transfer(kSend, call.text(0), call.text(1), call.text(2));
  }
};

// ---------------------------------------------------------------------------
// The window

class WindowMetrics : public SessionPart {
 public:
  using SessionPart::SessionPart;

  std::string_view name() const override { return "autECLWinMetrics"; }
  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_events(with_base({
        writable<&WindowMetrics::title>("WindowTitle"),
        writable<&WindowMetrics::number<&ApiWindow::x, ApiWindow::kMove>>("Xpos"),
        writable<&WindowMetrics::number<&ApiWindow::y, ApiWindow::kMove>>("Ypos"),
        writable<&WindowMetrics::number<&ApiWindow::width, ApiWindow::kSize>>("Width"),
        writable<&WindowMetrics::number<&ApiWindow::height, ApiWindow::kSize>>("Height"),
        writable<&WindowMetrics::state<ApiWindow::kVisible, ApiWindow::kInvisible>>("Visible"),
        writable<&WindowMetrics::state<ApiWindow::kActive, ApiWindow::kInactive>>("Active"),
        writable<&WindowMetrics::state<ApiWindow::kMinimized, ApiWindow::kRestored>>("Minimized"),
        writable<&WindowMetrics::state<ApiWindow::kMaximized, ApiWindow::kRestored>>("Maximized"),
        writable<&WindowMetrics::state<ApiWindow::kRestored, 0>>("Restored"),
        method<&WindowMetrics::get_rectangle>("GetWindowRect", "&Left, &Top, &Right, &Bottom"),
        method<&WindowMetrics::set_rectangle>("SetWindowRect", "Left, Top, Right, Bottom"),
    }));
    return list;
  }

 private:
  ScriptValue title(ScriptCall& call) {
    if (call.assigns) {
      return link_->rename(call.text(0)), ScriptValue();
    }
    return link_->window().title;
  }
  /// Return or change a number of the window.
  /// @tparam kNumber  The number.
  /// @tparam kFlag    The flag for a change of it.
  template <int ApiWindow::*kNumber, int kFlag>
  ScriptValue number(ScriptCall& call) {
    ApiWindow window = link_->window();
    if (!call.assigns) {
      return window.*kNumber;
    }
    window.*kNumber = call.number(0);
    window.flags = kFlag;
    return link_->set_window(window), ScriptValue();
  }
  /// Return or change a state of the window.
  /// @tparam kOn   The flag for the state.
  /// @tparam kOff  The flag for the end of the state, or 0.
  template <int kOn, int kOff>
  ScriptValue state(ScriptCall& call) {
    if (!call.assigns) {
      return (link_->window().flags & kOn) != 0;
    }
    ApiWindow window;
    window.flags = call.flag(0) ? kOn : kOff;
    if (window.flags != 0) {
      link_->set_window(window);
    }
    return {};
  }
  ScriptValue get_rectangle(ScriptCall& call) {
    const ApiWindow window = link_->window();
    call.arguments = {window.x, window.y, window.x + window.width, window.y + window.height};
    call.outputs = {0, 1, 2, 3};
    return {};
  }
  ScriptValue set_rectangle(ScriptCall& call) {
    ApiWindow window;
    window.flags = ApiWindow::kMove | ApiWindow::kSize;
    window.x = call.number(0);
    window.y = call.number(1);
    window.width = call.number(2) - window.x;
    window.height = call.number(3) - window.y;
    return link_->set_window(window), ScriptValue();
  }
};

// ---------------------------------------------------------------------------
// The session

class SessionObject : public SessionPart {
 public:
  explicit SessionObject(std::shared_ptr<ScriptLink> link)
      : SessionPart(std::move(link)), space_(make_presentation_space(link_)), area_(make_information_area(link_)),
        transfer_(std::make_shared<FileTransfer>(link_)), window_(std::make_shared<WindowMetrics>(link_)) {}

  std::string_view name() const override { return "autECLSession"; }
  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_events(with_base({
        property<&SessionObject::part<&SessionObject::space_>>("autECLPS"),
        property<&SessionObject::part<&SessionObject::area_>>("autECLOIA"),
        property<&SessionObject::part<&SessionObject::transfer_>>("autECLXfer"),
        property<&SessionObject::part<&SessionObject::window_>>("autECLWinMetrics"),
        method<&SessionObject::watch_session>("RegisterSessionEvent", "Type"),
        method<&SessionObject::end_session>("UnregisterSessionEvent"),
    }));
    return list;
  }
  std::span<const ScriptEventType> events() const override {
    static constexpr ScriptEventType kNames[] = {
        kCommunicationEvent, {"NotifyCommError"}, stop_event("NotifyCommStop"),
        {"NotifySessionEvent", "long Type"}, {"NotifySessionError"}, stop_event("NotifySessionStop")};
    return kNames;
  }

 private:
  static constexpr WatchKind kSession = {"NotifySessionEvent", "NotifySessionError", "NotifySessionStop", ApiWatch::Update,
                                         true};

  template <ObjectPointer SessionObject::*kPart>
  ScriptValue part(ScriptCall&) { return this->*kPart; }
  /// Start the events for the screen with 1, for the information line with 2,
  /// and for both with 3. These are also the numbers of ApiChange.
  ScriptValue watch_session(ScriptCall& call) {
    const int changes = call.number(0, kScreenChange | kAreaChange) & (kScreenChange | kAreaChange);
    return start_watch(kSession, changes), ScriptValue();
  }
  ScriptValue end_session(ScriptCall&) { return stop_watch(kSession), ScriptValue(); }

  ObjectPointer space_, area_, transfer_, window_;
};

// ---------------------------------------------------------------------------
// The list and the manager of the sessions

/// One session in the list.
class ConnectionItem : public SessionPart {
 public:
  using SessionPart::SessionPart;
  std::string_view name() const override { return "autECLConnection"; }
  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_base({});
    return list;
  }
  std::span<const ScriptEventType> events() const override { return {}; }
};

class ConnectionList : public ScriptObject {
 public:
  explicit ConnectionList(ScriptHost& host) : host_(host), client_(host, host.new_client()) { update(); }

  std::string_view name() const override { return "autECLConnList"; }
  std::span<const ScriptMember> members() const override {
    static constexpr ScriptMember kList[] = {
        property<&ConnectionList::count>("Count"),
        method<&ConnectionList::item>("Item", "Index"),
        method<&ConnectionList::refresh>("Refresh", "[Plane]"),
        method<&ConnectionList::find_handle>("FindConnectionByHandle", "Handle"),
        method<&ConnectionList::find_name>("FindConnectionByName", "Name"),
    };
    return kList;
  }

 private:
  void update() {
    letters_.clear();
    for (const ApiSession& session : client_.sessions()) {
      letters_ += session.letter;
    }
  }
  /// Return the object for a session, or no object if the list does not have it.
  ScriptValue make(char letter) {
    if (letters_.find(letter) == std::string::npos) {
      return ObjectPointer();
    }
    auto link = std::make_shared<ScriptLink>(host_);
    link->select(letter);
    return std::make_shared<ConnectionItem>(std::move(link));
  }

  ScriptValue refresh(ScriptCall&) { return update(), ScriptValue(); }
  ScriptValue count(ScriptCall&) { return static_cast<int>(letters_.size()); }
  ScriptValue item(ScriptCall& call) {
    const int index = call.number(0);
    if (index < 1 || index > static_cast<int>(letters_.size())) {
      throw HostAccessError(ApiResult::NoSession, "There is no session with this number in the list.");
    }
    return make(letters_[static_cast<std::size_t>(index) - 1]);
  }
  ScriptValue find_handle(ScriptCall& call) { return make(static_cast<char>(call.number(0))); }
  ScriptValue find_name(ScriptCall& call) {
    const std::string name = call.text(0);
    return make(name.size() == 1 ? static_cast<char>(name[0] >= 'a' && name[0] <= 'z' ? name[0] - 32 : name[0]) : '\0');
  }

  ScriptHost& host_;
  ApiClient client_;
  std::string letters_;
};

class ConnectionManager : public ScriptObject {
 public:
  explicit ConnectionManager(ScriptHost& host)
      : host_(host), client_(host, host.new_client()), list_(std::make_shared<ConnectionList>(host)) {}

  std::string_view name() const override { return "autECLConnMgr"; }
  std::span<const ScriptMember> members() const override {
    static constexpr ScriptMember kList[] = {
        property<&ConnectionManager::list>("autECLConnList"),
        method<&ConnectionManager::start>("StartConnection", "Parameters"),
        method<&ConnectionManager::stop>("StopConnection", "Session, [Parameters]"),
        method<&ConnectionManager::watch>("RegisterStartEvent"),
        method<&ConnectionManager::end_watch>("UnregisterStartEvent"),
    };
    return kList;
  }
  std::span<const ScriptEventType> events() const override {
    static constexpr ScriptEventType kNames[] = {{"NotifyStartEvent", "long Handle, VARIANT_BOOL Started"},
                                                 {"NotifyStartError"}, stop_event("NotifyStartStop")};
    return kNames;
  }

  void poll(const std::function<void(ScriptEvent&)>& fire) override {
    std::vector<ScriptEvent> out;
    {
      const std::lock_guard lock(mutex_);
      if (ended_) {
        out.push_back({"NotifyStartStop", {{0}, {}, false}});
        ended_ = false;
      }
      if (known_) {
        const std::string now = letters();
        const auto tell = [&](const std::string& all, const std::string& other, bool started) {
          for (const char letter : all) {
            if (other.find(letter) == std::string::npos) {
              out.push_back({"NotifyStartEvent", {{static_cast<int>(letter), started}, {}, false}});
            }
          }
        };
        tell(now, *known_, true);
        tell(*known_, now, false);
        known_ = now;
      }
    }
    std::ranges::for_each(out, fire);
  }

 private:
  /// Return the letters of all sessions.
  std::string letters() {
    std::string out;
    for (const ApiSession& session : client_.sessions()) {
      out += session.letter;
    }
    return out;
  }

  ScriptValue list(ScriptCall&) { return ObjectPointer(list_); }
  ScriptValue start(ScriptCall& call) {
    // The profile selects the host, and it can play a macro.
    check_files(host_);
    return start_session(client_, call.text(0)), ScriptValue();
  }
  ScriptValue stop(ScriptCall& call) {
    const std::string name = call.text(0);
    const bool is_letter = name.size() == 1 && !(name[0] >= '0' && name[0] <= '9');
    const int letter = is_letter ? (name[0] >= 'a' ? name[0] - 32 : name[0]) : call.number(0);
    return stop_session(client_, static_cast<char>(letter), call.text(1)), ScriptValue();
  }
  ScriptValue watch(ScriptCall&) {
    const std::lock_guard lock(mutex_);
    known_ = letters();
    return {};
  }
  ScriptValue end_watch(ScriptCall&) {
    const std::lock_guard lock(mutex_);
    ended_ = known_.has_value();
    known_.reset();
    return {};
  }

  ScriptHost& host_;
  ApiClient client_;
  std::shared_ptr<ConnectionList> list_;
  std::mutex mutex_;  ///< For the two values below. The events come from a different thread.
  std::optional<std::string> known_;  ///< The sessions that the script knows, or no value without a watch.
  bool ended_ = false;
};

// ---------------------------------------------------------------------------
// The names of a script

class Globals : public ScriptObject {
 public:
  explicit Globals(ScriptHost& host)
      : link_(std::make_shared<ScriptLink>(host, host.own_session()->letter())),
        session_(std::make_shared<SessionObject>(link_)) {}

  std::string_view name() const override { return "OpenPCOMM"; }
  std::span<const ScriptMember> members() const override {
    static constexpr ScriptMember kList[] = {
        property<&Globals::session>("autECLSession"),
        property<&Globals::session_name>("ThisSessionName"),
        method<&Globals::play>("autECLMacro", "Name"),
    };
    return kList;
  }

 private:
  ScriptValue session(ScriptCall&) { return session_; }
  ScriptValue session_name(ScriptCall&) { return std::string(1, link_->letter()); }
  ScriptValue play(ScriptCall& call) { return play_macro(*link_, call.text(0)), ScriptValue(); }

  std::shared_ptr<ScriptLink> link_;
  ObjectPointer session_;
};

/// A class that a script can make.
struct Factory {
  std::string_view name;
  ObjectPointer (*make)(ScriptHost& host);
};

/// Make an object of a session that has no session yet.
template <typename Object>
ObjectPointer make_part(ScriptHost& host) {
  return std::make_shared<Object>(std::make_shared<ScriptLink>(host));
}

constexpr Factory kFactories[] = {
    {"autECLConnList", [](ScriptHost& host) -> ObjectPointer { return std::make_shared<ConnectionList>(host); }},
    {"autECLConnMgr", [](ScriptHost& host) -> ObjectPointer { return std::make_shared<ConnectionManager>(host); }},
    {"autECLOIA", [](ScriptHost& host) { return make_information_area(std::make_shared<ScriptLink>(host)); }},
    {"autECLPS", [](ScriptHost& host) { return make_presentation_space(std::make_shared<ScriptLink>(host)); }},
    {"autECLScreenDesc", [](ScriptHost&) { return make_screen_description(); }},
    {"autECLScreenReco", [](ScriptHost&) { return make_screen_recognition(); }},
    {"autECLSession", make_part<SessionObject>},
    {"autECLWinMetrics", make_part<WindowMetrics>},
    {"autECLXfer", make_part<FileTransfer>},
};

}  // namespace

std::span<const std::string_view> script_class_names() {
  static const auto names = [] {
    std::array<std::string_view, std::size(kFactories)> out;
    std::ranges::transform(kFactories, out.begin(), &Factory::name);
    return out;
  }();
  return names;
}

std::shared_ptr<ScriptObject> make_script_object(ScriptHost& host, std::string_view name) {
  constexpr std::string_view kProgram = "PCOMM.";
  if (ascii::same(name.substr(0, kProgram.size()), kProgram)) {
    name.remove_prefix(kProgram.size());
  }
  const auto found = std::ranges::find_if(kFactories, [name](const Factory& item) { return ascii::same(item.name, name); });
  return found == std::end(kFactories) ? nullptr : found->make(host);
}

std::shared_ptr<ScriptObject> make_script_globals(ScriptHost& host) { return std::make_shared<Globals>(host); }

}  // namespace openpcomm
