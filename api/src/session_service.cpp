// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/session_service.h"

#include <algorithm>

#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

/// Return true if an operation uses the screen or the keyboard. It waits
/// while a different program has the lock ApiLock::Screen.
bool needs_screen(ApiOperation operation) {
  using enum ApiOperation;
  constexpr ApiOperation kList[] = {Look, Press, Write, Point, Hold, Transfer, Play};
  return std::ranges::count(kList, operation) > 0;
}

/// Return true if a program can do an operation when the user does not permit
/// programs to use the session.
bool is_control(ApiOperation operation) {
  using enum ApiOperation;
  constexpr ApiOperation kList[] = {Describe, Connect, LimitIdle, Stop};
  return std::ranges::count(kList, operation) > 0;
}

/// Return true if an operation changes the window.
bool needs_window(ApiOperation operation) {
  return operation == ApiOperation::SetWindow || operation == ApiOperation::Rename;
}

/// Return the result for a keyboard that does not accept input.
/// @param info          The state of the session.
/// @param transferring  True if a file transfer operates.
ApiResult input_result(const OperatorInfo& info, bool transferring) {
  if (transferring || info.inhibit == Inhibit::Wait || info.inhibit == Inhibit::System) {
    return ApiResult::Busy;
  }
  return info.inhibit == Inhibit::None ? ApiResult::Ok : ApiResult::Locked;
}

/// Return true if a key operates while the keyboard is locked.
bool unlocks(Key key) {
  return key == Key::Reset || key == Key::Attention || key == Key::SysReq || key == Key::HoldScreen;
}

/// Read the key codes of a request.
std::vector<std::uint32_t> read_codes(ByteView data) {
  Archive archive(data);
  std::vector<std::uint32_t> out;
  archive.list(out);
  return out;
}

/// Return the events without the sign that the session closed.
int without_end(int events) { return events & ~kSessionClosed; }

}  // namespace

ServiceSession* SessionService::session_of(char letter) {
  const auto all = host_.sessions();
  const auto found = std::ranges::find_if(all, [letter](const ServiceSession* item) { return item->describe().letter == letter; });
  return found == all.end() ? nullptr : *found;
}

SessionService::Watcher* SessionService::find(State& state, Client client, ApiWatch watch) {
  const auto found = std::ranges::find_if(state.watchers, [&](const Watcher& item) {
    return item.client == client && item.watch == watch;
  });
  return found == state.watchers.end() ? nullptr : &*found;
}

bool SessionService::is_locked(const State& state, ApiLock lock, Client client) {
  const auto& line = state.locks[static_cast<int>(lock)];
  return !line.empty() && line.front() != client;
}

ApiReply SessionService::answer(const ApiRequest& request, bool own) {
  switch (request.operation) {
    case ApiOperation::List: {
      Archive archive;
      std::vector<ApiSession> list;
      for (const ServiceSession* session : host_.sessions()) {
        list.push_back(session->describe());
      }
      archive.list(list, [&](ApiSession& item) { item.archive(archive); });
      return {.number = static_cast<int>(list.size()), .data = archive.take()};
    }
    case ApiOperation::Start: return start(request);
    case ApiOperation::Leave:
      leave([&](Client client) { return client == request.client; });
      return {};
    default: break;
  }
  ServiceSession* const session = session_of(request.session);
  if (session == nullptr) {
    // A program can read the last events of a session that stopped.
    const auto known = states_.find(request.session);
    if (known == states_.end()) {
      return {ApiResult::NoSession};
    }
    return request.operation == ApiOperation::Events ? events(request, known->second, false) : ApiReply{ApiResult::Closed};
  }
  if (!own && !session->describe().permitted && !is_control(request.operation)) {
    return {ApiResult::NoSession};
  }
  State& state = states_[request.session];
  if (state.ended) {
    state = {};  // This is a new session with the letter of an old one.
  }
  if (request.operation == ApiOperation::Events) {
    return events(request, state, true);
  }
  if ((needs_screen(request.operation) && is_locked(state, ApiLock::Screen, request.client)) ||
      (needs_window(request.operation) && is_locked(state, ApiLock::Window, request.client))) {
    return {ApiResult::Queued};
  }
  return use_session(request, *session, state);
}

/// Do a request for one session.
ApiReply SessionService::use_session(const ApiRequest& request, ServiceSession& session, State& state) {
  Session& terminal = session.session();
  switch (request.operation) {
    case ApiOperation::Describe: return {.data = to_bytes(session.describe())};
    case ApiOperation::Look: {
      ApiView view = make_view(session);
      view.held = state.held_by.has_value();
      return {.data = to_bytes(std::move(view))};
    }
    case ApiOperation::Open: return {open(request, state)};
    case ApiOperation::Close: close(request.client, state, false); return {};
    case ApiOperation::Press: return press(request, session);
    case ApiOperation::Write: return write(request, session);
    case ApiOperation::Point:
      if (request.numbers[0] < 0 || request.numbers[0] >= terminal.screen().size()) {
        return {ApiResult::BadPosition};
      }
      if (terminal.is_transferring()) {
        return {ApiResult::Busy};
      }
      terminal.point(request.numbers[0]);
      session.flush();
      return {};
    case ApiOperation::Hold:
      if (request.numbers[0] != 0) {
        if (state.held_by && *state.held_by != request.client) {
          return {ApiResult::InUse};
        }
        state.held_by = request.client;
      } else if (state.held_by == request.client) {
        state.held_by.reset();
      } else {
        return {ApiResult::NoWatch};
      }
      return {};
    case ApiOperation::Watch: return {watch(request, session, state)};
    case ApiOperation::Unwatch: {
      const auto what = static_cast<ApiWatch>(request.numbers[0]);
      const auto removed = std::erase_if(state.watchers, [&](const Watcher& item) {
        return item.client == request.client && item.watch == what;
      });
      return {removed > 0 ? ApiResult::Ok : ApiResult::NoWatch};
    }
    case ApiOperation::NextKey: return next_key(request, state);
    case ApiOperation::Beep: session.beep(); return {};
    case ApiOperation::Lock: return {lock(request, state)};
    case ApiOperation::Transfer: {
      if (terminal.is_transferring()) {
        return {ApiResult::Busy};
      }
      return {session.transfer(request.numbers[0] != 0, request.text, request.numbers[1])};
    }
    case ApiOperation::Progress: return {.data = to_bytes(session.progress())};
    case ApiOperation::CancelTransfer: session.cancel_transfer(); return {};
    case ApiOperation::Play: return {request.numbers[0] != 0 ? session.play_text(request.text) : session.play(request.text)};
    case ApiOperation::Connect: return {session.connect(request.numbers[0] != 0)};
    case ApiOperation::LimitIdle: session.limit_idle(std::chrono::minutes(request.numbers[0])); return {};
    case ApiOperation::Stop: return {host_.stop(session, static_cast<ApiSave>(request.numbers[0]))};
    case ApiOperation::GetWindow: return {.data = to_bytes(session.window())};
    case ApiOperation::SetWindow: {
      const auto window = from_bytes<ApiWindow>(request.data);
      return {window ? session.set_window(*window) : ApiResult::BadParameter};
    }
    case ApiOperation::Rename: {
      const ApiResult result = session.rename(static_cast<ApiName>(request.numbers[0]), request.text);
      if (result == ApiResult::Ok && !request.text.empty() && std::ranges::count(state.renamed, request.client) == 0) {
        state.renamed.push_back(request.client);
      }
      return {result};
    }
    case ApiOperation::Print: return {session.perform(ApiCommand::PrintScreen)};
    case ApiOperation::OpenFields:
    case ApiOperation::CloseFields:
    case ApiOperation::SendFields:
    case ApiOperation::ReadFields:
    case ApiOperation::TakeFields: return use_fields(request, session, state);
    default: return {ApiResult::NotSupported};
  }
}

ApiReply SessionService::start(const ApiRequest& request) {
  char letter = request.session;
  if (letter != 0 && session_of(letter) != nullptr) {
    return {ApiResult::InUse};
  }
  const ApiResult result = host_.start(request.text, letter, static_cast<ApiShow>(request.numbers[0]));
  return {result, letter};
}

/// Use a session. A program that uses it already can change how it shares.
ApiResult SessionService::open(const ApiRequest& request, State& state) {
  if (request.numbers[0] < 0 || request.numbers[0] > static_cast<int>(ApiSharing::ReadWrite)) {
    return ApiResult::BadParameter;
  }
  const Use wanted{request.client, static_cast<ApiSharing>(request.numbers[0]), request.text};
  const bool free = std::ranges::all_of(state.uses, [&](const Use& use) {
    return use.client == wanted.client || (use.key == wanted.key && can_share(use.sharing, wanted.sharing));
  });
  if (!free) {
    return ApiResult::InUse;
  }
  std::erase_if(state.uses, [&](const Use& use) { return use.client == wanted.client; });
  state.uses.push_back(wanted);
  return ApiResult::Ok;
}

/// Stop the use of a session by a program.
/// @param all  True to stop also the watches, and to remove the names.
void SessionService::close(Client client, State& state, bool all) {
  std::erase_if(state.uses, [&](const Use& use) { return use.client == client; });
  if (state.held_by == client) {
    state.held_by.reset();
  }
  for (auto& line : state.locks) {
    std::erase(line, client);
  }
  if (all) {
    std::erase_if(state.watchers, [&](const Watcher& item) { return item.client == client; });
  }
}

/// Do keys until one of them locks the keyboard.
/// @return The number of keys that the session has now.
ApiReply SessionService::press(const ApiRequest& request, ServiceSession& session) {
  ApiReply reply;
  const std::vector<std::uint32_t> codes = read_codes(request.data);
  for (const std::uint32_t code : codes) {
    Session& terminal = session.session();
    if (code == api_command(ApiCommand::ResetError)) {
      const ApiResult state = input_result(terminal.info(), terminal.is_transferring());
      if (state == ApiResult::Locked && terminal.info().inhibit != Inhibit::NotConnected) {
        terminal.key(Key::Reset);
      }
      ++reply.number;
      continue;
    }
    if ((code & kApiCommand) != 0) {
      reply.result = session.perform(static_cast<ApiCommand>(code & 0xff));
      if (reply.result != ApiResult::Ok) {
        break;
      }
      ++reply.number;
      continue;
    }
    const bool is_key = (code & kApiKey) != 0;
    const Key key = static_cast<Key>(code & 0xff);
    if (is_key && key > Key::EditMode) {
      reply.result = ApiResult::BadParameter;
      break;
    }
    reply.result = input_result(terminal.info(), terminal.is_transferring());
    if (reply.result != ApiResult::Ok && !(is_key && unlocks(key) && !terminal.is_transferring() &&
                                           terminal.info().inhibit != Inhibit::NotConnected)) {
      break;
    }
    if (is_key) {
      terminal.key(key);
    } else {
      terminal.type(static_cast<char32_t>(code));
    }
    ++reply.number;
    const ApiResult after = input_result(terminal.info(), false);
    reply.result = after == ApiResult::Locked && !(is_key && unlocks(key)) ? after : ApiResult::Ok;
    if (reply.result != ApiResult::Ok) {
      break;  // The session did not accept the key, for example in a protected field.
    }
  }
  session.flush();
  return reply;
}

/// Write text into the input fields from a position. The cursor stays.
/// @return The number of characters that have an input position. The result
///         is Locked if a character, which is not a blank, had none.
ApiReply SessionService::write(const ApiRequest& request, ServiceSession& session) {
  Session& terminal = session.session();
  const Screen& screen = terminal.screen();
  const int start = request.numbers[0];
  if (start < 0 || start >= screen.size()) {
    return {ApiResult::BadPosition};
  }
  if (const ApiResult state = input_result(terminal.info(), terminal.is_transferring()); state != ApiResult::Ok) {
    return {state};
  }
  std::string text;
  ApiReply reply;
  const FieldScreen* const fields = terminal.fields();
  int position = start;
  for (std::string_view rest = request.text; !rest.empty(); ++position) {
    // Control characters have no function in this text.
    const char32_t character = std::max(take_utf8(rest), U' ');
    append_utf8(text, character);
    const bool accepted = fields == nullptr || (position < screen.size() && fields->accepts(position));
    reply.number += accepted ? 1 : 0;
    if (!accepted && character != U' ') {
      reply.result = ApiResult::Locked;
    }
  }
  if (reply.number == 0) {
    return reply;
  }
  const int cursor = screen.cursor();
  terminal.point(start);
  terminal.paste(text, {.wrap = true});
  if (fields != nullptr && terminal.info().inhibit == Inhibit::None) {
    terminal.point(cursor);
  }
  session.flush();
  return reply;
}

ApiResult SessionService::watch(const ApiRequest& request, ServiceSession& session, State& state) {
  const auto notice = request.data.empty() ? ApiNotice{} : from_bytes<ApiNotice>(request.data);
  if (!notice || request.numbers[0] < 0 || request.numbers[0] >= kApiWatchCount) {
    return ApiResult::BadParameter;
  }
  Watcher watcher;
  watcher.client = request.client;
  watcher.watch = static_cast<ApiWatch>(request.numbers[0]);
  watcher.options = request.numbers[1];
  watcher.all_keys = request.numbers[2] != 0;
  watcher.notice = *notice;
  // Only one program can have the keys or the clicks of the user.
  const bool is_input = watcher.watch == ApiWatch::Keys || watcher.watch == ApiWatch::Clicks;
  const bool used = is_input && std::ranges::any_of(state.watchers, [&](const Watcher& item) {
    return item.watch == watcher.watch && item.client != request.client;
  });
  if (used) {
    return ApiResult::InUse;
  }
  if (Watcher* const old = find(state, request.client, watcher.watch)) {
    *old = std::move(watcher);
  } else {
    state.watchers.push_back(std::move(watcher));
  }
  state.last = make_view(session);
  return ApiResult::Ok;
}

/// Return the events of a watch and forget them.
/// @param exists  False if the session stopped.
ApiReply SessionService::events(const ApiRequest& request, State& state, bool exists) {
  Watcher* const watcher = find(state, request.client, static_cast<ApiWatch>(request.numbers[0]));
  if (watcher == nullptr) {
    return {ApiResult::NoWatch};
  }
  const int events = without_end(watcher->events);
  if (request.numbers[1] == 0) {
    watcher->events = 0;
  }
  return {exists || events != 0 ? ApiResult::Ok : ApiResult::Closed, events};
}

ApiReply SessionService::next_key(const ApiRequest& request, State& state) {
  Watcher* const watcher = find(state, request.client, request.numbers[0] != 0 ? ApiWatch::Clicks : ApiWatch::Keys);
  if (watcher == nullptr) {
    return {ApiResult::NoWatch};
  }
  if (watcher->keys.empty()) {
    return {ApiResult::Empty};
  }
  // The program learns one time that keys are lost.
  const bool lost = std::exchange(watcher->lost_keys, false);
  const std::uint32_t code = watcher->keys.front();
  watcher->keys.pop_front();
  return {.result = ApiResult::Ok, .number = static_cast<int>(code), .text = lost ? "lost" : ""};
}

ApiResult SessionService::lock(const ApiRequest& request, State& state) {
  if (request.numbers[0] != 0 && request.numbers[0] != 1) {
    return ApiResult::BadParameter;
  }
  auto& line = state.locks[request.numbers[0]];
  const auto own = std::ranges::find(line, request.client);
  if (request.numbers[1] == 0) {
    if (own == line.end() || own != line.begin()) {
      return ApiResult::InUse;
    }
    line.pop_front();
    return ApiResult::Ok;
  }
  if (line.empty() || own == line.begin()) {
    if (line.empty()) {
      line.push_back(request.client);
    }
    return ApiResult::Ok;
  }
  if (request.numbers[2] == 0) {
    return ApiResult::InUse;
  }
  if (own == line.end()) {
    line.push_back(request.client);
  }
  return ApiResult::Queued;
}

/// Stop each use by some programs.
/// @param ended  Returns true for these programs.
void SessionService::leave(const std::function<bool(Client)>& ended) {
  for (auto& [letter, state] : states_) {
    std::vector<Client> clients;
    const auto add = [&](Client client) {
      if (ended(client) && std::ranges::count(clients, client) == 0) {
        clients.push_back(client);
      }
    };
    std::ranges::for_each(state.uses, add, &Use::client);
    std::ranges::for_each(state.watchers, add, &Watcher::client);
    std::ranges::for_each(state.renamed, add);
    std::ranges::for_each(state.devices, add, &Device::client);
    for (const auto& line : state.locks) {
      std::ranges::for_each(line, add);
    }
    if (state.held_by) {
      add(*state.held_by);
    }
    for (const Client client : clients) {
      close(client, state, true);
      ServiceSession* const session = session_of(letter);
      std::erase_if(state.devices, [&](const Device& device) {
        if (auto* const terminal = session == nullptr ? nullptr : dynamic_cast<Session3270*>(&session->session());
            device.client == client && terminal != nullptr) {
          terminal->terminal().devices().remove(device.id);
        }
        return device.client == client;
      });
      if (std::erase(state.renamed, client) > 0 && session != nullptr) {
        session->rename(ApiName::Window, {});
        session->rename(ApiName::TaskList, {});
      }
    }
  }
}

void SessionService::clean(const std::function<bool(std::uint32_t)>& is_active) {
  if (!states_.empty()) {
    leave([&](Client client) { return !is_active(static_cast<std::uint32_t>(client >> 32)); });
  }
}

/// Keep events for the programs, and tell them.
/// @param watch   The type of the watch.
/// @param events  The ApiChange values, or 0 if the watch has none.
void SessionService::tell(char letter, ApiWatch watch, int events) {
  const auto state = states_.find(letter);
  if (state == states_.end()) {
    return;
  }
  for (Watcher& watcher : state->second.watchers) {
    if (watcher.watch != watch) {
      continue;
    }
    const int code = events & (watcher.options | kSessionClosed);
    if (code != 0) {
      watcher.events |= code;
      host_.notify(watcher.notice, api_event_code(watch, code));
    }
  }
}

void SessionService::changed(ServiceSession& session, bool by_host) {
  const char letter = session.describe().letter;
  const auto found = states_.find(letter);
  if (found == states_.end()) {
    return;
  }
  State& state = found->second;
  deliver_fields(session, state);
  const bool watched = std::ranges::any_of(state.watchers, [](const Watcher& item) {
    return item.watch == ApiWatch::Update || item.watch == ApiWatch::Communication;
  });
  if (!watched) {
    return;
  }
  ApiView now = make_view(session);
  if (state.last) {
    int events = 0;
    if (now.cells != state.last->cells || now.columns() != state.last->columns()) {
      events |= kScreenChange | (by_host ? kScreenByHost : 0);
    }
    OperatorInfo old = state.last->info;
    old.row = now.info.row;  // The place of the cursor is not a part of the area.
    old.column = now.info.column;
    events |= old == now.info ? 0 : kAreaChange;
    if (events != 0) {
      tell(letter, ApiWatch::Update, events);
    }
    if (now.session.connected != state.last->session.connected) {
      tell(letter, ApiWatch::Communication, now.session.connected ? kConnected : kDisconnected);
    }
  }
  state.last = std::move(now);
}

// ---------------------------------------------------------------------------
// Structured fields

void SessionService::attach(ServiceSession& session) {
  const auto state = states_.find(session.describe().letter);
  auto* const terminal = dynamic_cast<Session3270*>(&session.session());
  if (state == states_.end() || terminal == nullptr) {
    return;
  }
  for (Device& device : state->second.devices) {
    terminal->terminal().devices().add(device.reply);
  }
}

ApiReply SessionService::use_fields(const ApiRequest& request, ServiceSession& session, State& state) {
  auto* const terminal = dynamic_cast<Session3270*>(&session.session());
  if (terminal == nullptr) {
    return {ApiResult::NotSupported};
  }
  if (request.operation == ApiOperation::OpenFields) {
    return open_fields(request, *terminal, state);
  }
  const int id = request.numbers[0], number = request.numbers[1];
  const auto device = std::ranges::find_if(state.devices, [&](const Device& item) {
    return item.client == request.client && item.id == id;
  });
  if (device == state.devices.end()) {
    return {ApiResult::NotOpen};
  }
  AuxiliaryDevices& devices = terminal->terminal().devices();
  const bool connected = session.describe().connected;
  switch (request.operation) {
    case ApiOperation::CloseFields: {
      const int pending = static_cast<int>(device->reads.size());
      devices.remove(id);
      state.devices.erase(device);
      return {ApiResult::Ok, pending};
    }
    case ApiOperation::SendFields:
      if (!connected) {
        return {ApiResult::Closed};
      }
      terminal->send_fields(id, request.data);
      session.flush();
      return {};
    case ApiOperation::ReadFields: {
      const auto notice = from_bytes<ApiNotice>(request.data);
      if (!notice) {
        return {ApiResult::BadParameter};
      }
      device->reads.push_back({number, *notice, std::nullopt});
      deliver_fields(session, state);
      return {};
    }
    default: break;
  }
  if (number == 0) {
    const Bytes* const next = devices.next(id);
    if (next == nullptr) {
      return {connected ? ApiResult::Empty : ApiResult::Closed};
    }
    if (next->size() > static_cast<std::size_t>(std::max(request.numbers[2], 0))) {
      return {ApiResult::BadParameter};
    }
    return {.data = *devices.take(id)};
  }
  const auto read = std::ranges::find(device->reads, number, &FieldRead::number);
  if (read == device->reads.end()) {
    return {ApiResult::NotFound};
  }
  if (!read->data && !read->lost) {
    return {ApiResult::Empty};
  }
  ApiReply reply{.result = read->lost ? ApiResult::Closed : ApiResult::Ok, .data = read->data.value_or(Bytes{})};
  device->reads.erase(read);
  return reply;
}

ApiReply SessionService::open_fields(const ApiRequest& request, Session3270& terminal, State& state) {
  Bytes reply = request.data;
  AuxiliaryDevices& devices = terminal.terminal().devices();
  const bool has_basic = devices.has(AuxiliaryDevices::kNoId);
  const auto id = devices.add(reply);
  if (!id) {
    return {has_basic && !find_device_id(reply) ? ApiResult::InUse : ApiResult::BadParameter};
  }
  state.devices.push_back({request.client, *id, reply, {}});
  return {.number = *id, .data = std::move(reply)};
}

/// Give the messages of the host to the programs that wait for them.
void SessionService::deliver_fields(ServiceSession& session, State& state) {
  if (state.devices.empty()) {
    return;
  }
  auto* const terminal = dynamic_cast<Session3270*>(&session.session());
  const bool connected = session.describe().connected;
  for (Device& device : state.devices) {
    for (FieldRead& read : device.reads) {
      if (read.data || read.lost) {
        continue;
      }
      read.data = terminal == nullptr ? std::nullopt : terminal->terminal().devices().take(device.id);
      read.lost = !read.data && !connected;
      if (!read.data && !read.lost) {
        break;
      }
      host_.notify(read.notice, 0);
    }
  }
}

bool SessionService::closing(ServiceSession& session) {
  const char letter = session.describe().letter;
  const auto state = states_.find(letter);
  const bool watched = state != states_.end() && std::ranges::count(state->second.watchers, ApiWatch::Closing, &Watcher::watch) > 0;
  tell(letter, ApiWatch::Closing, kCloseRequest);
  return watched;
}

bool SessionService::take_key(ServiceSession& session, std::uint32_t code) {
  const auto found = states_.find(session.describe().letter);
  if (found == states_.end()) {
    return false;
  }
  State& state = found->second;
  const auto watcher = std::ranges::find(state.watchers, ApiWatch::Keys, &Watcher::watch);
  // The keys that send the screen to the host.
  const bool is_key = (code & kApiKey) != 0;
  const Key key = static_cast<Key>(code & 0xff);
  const bool sends = is_key && (key <= Key::SysReq || key == Key::Help || key == Key::Print || key == Key::RollUp ||
                                key == Key::RollDown || key == Key::TestRequest);
  if (watcher != state.watchers.end() && (watcher->all_keys || sends)) {
    if (watcher->keys.size() >= static_cast<std::size_t>(std::max(watcher->options, 1))) {
      watcher->lost_keys = true;
    } else {
      watcher->keys.push_back(code);
      host_.notify(watcher->notice, 0);
    }
    return true;
  }
  if (state.held_by) {
    session.beep();
    return true;
  }
  return false;
}

bool SessionService::take_click(ServiceSession& session, int click, int position) {
  const auto found = states_.find(session.describe().letter);
  if (found == states_.end()) {
    return false;
  }
  auto& watchers = found->second.watchers;
  const auto watcher = std::ranges::find(watchers, ApiWatch::Clicks, &Watcher::watch);
  if (watcher == watchers.end() || (click & ~watcher->options) != 0) {
    return false;
  }
  constexpr std::size_t kMostClicks = 100;
  if (watcher->keys.size() < kMostClicks) {
    watcher->keys.push_back(static_cast<std::uint32_t>(click | position));
    host_.notify(watcher->notice, 0);
  }
  return true;
}

void SessionService::closed(char letter) {
  for (int watch = 0; watch < kApiWatchCount; ++watch) {
    tell(letter, static_cast<ApiWatch>(watch), kSessionClosed);
  }
  const auto state = states_.find(letter);
  if (state != states_.end()) {
    state->second.ended = true;
  }
}

}  // namespace openpcomm
