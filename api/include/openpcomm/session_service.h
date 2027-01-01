// SPDX-License-Identifier: AGPL-3.0-only
// The part of the emulator that answers the requests of other programs.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openpcomm/api_types.h"
#include "openpcomm/session3270.h"

namespace openpcomm {

/// One session of the emulator, as the service sees it. The functions that
/// the emulator does not have return ApiResult::NotSupported.
class ServiceSession {
 public:
  virtual ~ServiceSession() = default;
  /// Return the data about the session.
  virtual ApiSession describe() const = 0;
  /// Return the terminal. It can change after each call.
  virtual Session& session() = 0;
  /// Send the output to the host and paint the screen.
  virtual void flush() = 0;
  /// Make a sound.
  virtual void beep() {}
  /// Connect to the host, or disconnect.
  virtual ApiResult connect(bool) { return ApiResult::NotSupported; }
  /// Disconnect after a time without an application of the host.
  virtual void limit_idle(std::chrono::minutes) {}
  /// Start a macro.
  virtual ApiResult play(const std::string&) { return ApiResult::NotSupported; }
  /// Play the content of a macro. The user gets no message about an error.
  virtual ApiResult play_text(const std::string&) { return ApiResult::NotSupported; }
  /// Do a function of the program.
  virtual ApiResult perform(ApiCommand) { return ApiResult::NotSupported; }
  /// Start a file transfer.
  /// @param send     True to send a file.
  /// @param command  The names of the files and the options.
  /// @param timeout  The longest wait for the host in seconds, or 0 for the
  ///                 time in the profile.
  virtual ApiResult transfer(bool send, const std::string& command, int timeout) {
    static_cast<void>(send);
    static_cast<void>(timeout);
    static_cast<void>(command);
    return ApiResult::NotSupported;
  }
  /// Return the state of the last file transfer.
  virtual ApiProgress progress() { return {}; }
  virtual void cancel_transfer() {}
  /// Return the block that the user marked.
  virtual std::optional<Block> mark() const { return std::nullopt; }
  /// Return the state of the window.
  virtual ApiWindow window() { return {}; }
  /// Change the window.
  virtual ApiResult set_window(const ApiWindow&) { return ApiResult::NotSupported; }
  /// Set a name, or the usual name again if the text is empty.
  virtual ApiResult rename(ApiName, const std::string&) { return ApiResult::NotSupported; }
};

/// The emulator, as the service sees it.
class ServiceHost {
 public:
  virtual ~ServiceHost() = default;
  /// Return the sessions, in the order of their letters.
  virtual std::vector<ServiceSession*> sessions() = 0;
  /// Start a session. No message box shows.
  /// @param profile  The path of the profile.
  /// @param letter   The letter, or 0 for the next free one. The function
  ///                 changes it to the letter of the new session.
  virtual ApiResult start(const std::string& profile, char& letter, ApiShow show) = 0;
  /// Stop a session. The user cannot prevent it. The session can be in the
  /// list until the program returns to its message loop.
  virtual ApiResult stop(ServiceSession& session, ApiSave save) = 0;
  /// Tell a program about an event.
  /// @param notice  The way to tell it.
  /// @param code    The code of the event.
  virtual void notify(const ApiNotice& notice, int code) = 0;
};

/// Makes the picture of a session for programs.
ApiView make_view(ServiceSession& session);

/// Answers the requests, and knows which program uses which session. No
/// function waits. Each object is for one emulator.
class SessionService {
 public:
  /// @param host  The emulator. It must live longer than the service.
  explicit SessionService(ServiceHost& host) : host_(host) {}

  /// Do a request.
  /// @param own  True for a request of the emulator, which can use each session.
  ApiReply answer(const ApiRequest& request, bool own = false);

  /// Learn that a session received data or did a key. Call it often: it
  /// does nothing if no program waits for an event.
  /// @param by_host  True if the data came from the host.
  void changed(ServiceSession& session, bool by_host);
  /// Learn that the host sounded the alarm.
  void alarm(ServiceSession& session) { tell(session.describe().letter, ApiWatch::Update, kAlarm); }
  /// Learn about a key of the user before the session does it.
  /// @param code  The key. Refer to kApiKey.
  /// @return True if the session must not do the key.
  bool take_key(ServiceSession& session, std::uint32_t code);
  /// Learn about a click of the user before the session does it.
  /// @param click     The ApiClick values for the button and for the type.
  /// @param position  The position, from 0.
  /// @return True if the session must not do the click.
  bool take_click(ServiceSession& session, int click, int position);
  /// Learn that the user wants to close a session.
  /// @return True if a program decides about it. Then the session stays.
  bool closing(ServiceSession& session);
  /// Learn that a session ended.
  void closed(char letter);
  /// Learn that a session has a new terminal, before it gets data.
  void attach(ServiceSession& session);

  /// Forget the programs that ended.
  /// @param is_active  Returns false for the number of a process that ended.
  void clean(const std::function<bool(std::uint32_t)>& is_active);

 private:
  using Client = std::uint64_t;

  /// A program that uses a session.
  struct Use {
    Client client = 0;
    ApiSharing sharing = ApiSharing::WriteSuper;
    std::string key;  ///< A program can share the session only if it has the same key.
  };
  /// A watch of a program.
  struct Watcher {
    Client client = 0;
    ApiWatch watch = ApiWatch::Update;
    int options = 0;   ///< The changes, the clicks or the largest number of keys.
    bool all_keys = true;  ///< False for only the keys that the host gets.
    ApiNotice notice;
    int events = 0;    ///< The events that the program did not read.
    std::deque<std::uint32_t> keys;  ///< The keys or the clicks.
    bool lost_keys = false;
  };
  /// A program that waits for structured fields and does other work.
  struct FieldRead {
    int number = 0;
    ApiNotice notice;
    std::optional<Bytes> data;
    bool lost = false;  ///< The connection to the host ended.
  };
  /// A program that exchanges structured fields with the host.
  struct Device {
    Client client = 0;
    int id = 0;
    Bytes reply;
    std::vector<FieldRead> reads;
  };
  /// What the programs do with one session.
  struct State {
    std::vector<Use> uses;
    std::vector<Watcher> watchers;
    std::optional<Client> held_by;
    std::deque<Client> locks[2];  ///< For each ApiLock, the owner and the programs that wait.
    std::optional<ApiView> last;  ///< The screen that the watchers know.
    std::vector<Client> renamed;
    std::vector<Device> devices;
    bool ended = false;  ///< The session stopped.
  };

  ApiReply use_session(const ApiRequest& request, ServiceSession& session, State& state);
  ApiReply start(const ApiRequest& request);
  ApiResult open(const ApiRequest& request, State& state);
  void close(Client client, State& state, bool all);
  ApiReply use_fields(const ApiRequest& request, ServiceSession& session, State& state);
  ApiReply open_fields(const ApiRequest& request, Session3270& terminal, State& state);
  void deliver_fields(ServiceSession& session, State& state);
  ApiReply press(const ApiRequest& request, ServiceSession& session);
  ApiReply write(const ApiRequest& request, ServiceSession& session);
  ApiResult watch(const ApiRequest& request, ServiceSession& session, State& state);
  ApiReply events(const ApiRequest& request, State& state, bool exists);
  ApiReply next_key(const ApiRequest& request, State& state);
  ApiResult lock(const ApiRequest& request, State& state);
  void leave(const std::function<bool(Client)>& ended);
  void tell(char letter, ApiWatch watch, int events);
  static Watcher* find(State& state, Client client, ApiWatch watch);
  static bool is_locked(const State& state, ApiLock lock, Client client);
  ServiceSession* session_of(char letter);

  ServiceHost& host_;
  std::map<char, State> states_;
};

}  // namespace openpcomm
