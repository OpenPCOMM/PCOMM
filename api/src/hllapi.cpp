// SPDX-License-Identifier: AGPL-3.0-only
// The numbers, the data and the return codes are from the public manual of
// the emulator programming interfaces.
#include "openpcomm/hllapi.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "hllapi_data.h"
#include "openpcomm/mnemonics.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

using namespace hllapi_code;
using namespace std::chrono_literals;

int hllapi_code_of(ApiResult result) {
  switch (result) {
    case ApiResult::Ok: return kOk;
    case ApiResult::NoEmulator:
    case ApiResult::NoSession:
    case ApiResult::NotOpen: return kNotConnected;
    case ApiResult::Busy:
    case ApiResult::Queued: return kBusy;
    case ApiResult::Locked: return kInhibited;
    case ApiResult::BadPosition: return kBadPosition;
    case ApiResult::BadParameter: return kParameter;
    case ApiResult::InUse: return kUnavailable;
    case ApiResult::NoWatch: return kNotStarted;
    case ApiResult::Empty: return kNoKey;
    case ApiResult::Closed: return kSessionStopped;
    case ApiResult::NotSupported: return kNotSupported;
    case ApiResult::NotFound: return kInhibited;
    case ApiResult::Failed: break;
  }
  return kSystemError;
}

Hllapi::Hllapi(HllapiSystem& system, std::uint64_t client, Layout layout)
    : system_(system), client_(system, client), layout_(layout) {}

Hllapi::~Hllapi() {
  for (const auto& [name, watch] : watches_) {
    if (watch.event != 0) {
      system_.close_event(watch.event);
    }
  }
  for (const auto& [address, size] : buffers_) {
    system_.release(address);
  }
}

/// Return the function with a number, or a null pointer.
Hllapi::Function Hllapi::find(int number) {
  static constexpr std::pair<int, Function> kFunctions[] = {
      {1, &Hllapi::connect},
      {2, &Hllapi::disconnect},
      {3, &Hllapi::send_key},
      {4, &Hllapi::wait},
      {5, &Hllapi::copy_screen},
      {6, &Hllapi::search_screen},
      {7, &Hllapi::query_cursor},
      {8, &Hllapi::copy_screen_part},
      {9, &Hllapi::set_options},
      {10, &Hllapi::query_sessions},
      {11, &Hllapi::reserve},
      {12, &Hllapi::release},
      {13, &Hllapi::copy_area},
      {14, &Hllapi::query_attribute},
      {15, &Hllapi::write_screen},
      {18, &Hllapi::pause},
      {20, &Hllapi::query_system},
      {21, &Hllapi::reset},
      {22, &Hllapi::query_session},
      {23, &Hllapi::start_updates},
      {24, &Hllapi::query_updates},
      {25, &Hllapi::stop_updates},
      {30, &Hllapi::search_field},
      {31, &Hllapi::find_field_position},
      {32, &Hllapi::find_field_length},
      {33, &Hllapi::write_field},
      {34, &Hllapi::copy_field},
      {40, &Hllapi::set_cursor},
      {41, &Hllapi::start_close},
      {42, &Hllapi::query_close},
      {43, &Hllapi::stop_close},
      {45, &Hllapi::query_more_attributes},
      {50, &Hllapi::start_keys},
      {51, &Hllapi::get_key},
      {52, &Hllapi::answer_key},
      {53, &Hllapi::stop_keys},
      {60, &Hllapi::lock_screen},
      {61, &Hllapi::lock_window},
      {80, &Hllapi::start_communication},
      {81, &Hllapi::query_communication},
      {82, &Hllapi::stop_communication},
      {90, &Hllapi::send_file},
      {91, &Hllapi::receive_file},
      {92, &Hllapi::cancel_file},
      {99, &Hllapi::convert_position},
      {101, &Hllapi::connect_window},
      {102, &Hllapi::disconnect_window},
      {103, &Hllapi::query_window_place},
      {104, &Hllapi::window_status},
      {105, &Hllapi::rename_task},
      {106, &Hllapi::rename_window},
      {110, &Hllapi::play_macro},
      {120, &Hllapi::open_fields},
      {121, &Hllapi::close_fields},
      {122, &Hllapi::query_buffer},
      {123, &Hllapi::allocate_buffer},
      {124, &Hllapi::free_buffer},
      {125, &Hllapi::complete_request},
      {126, &Hllapi::read_fields},
      {127, &Hllapi::write_fields},
  };
  const auto found = std::ranges::find(kFunctions, number, &std::pair<int, Function>::first);
  return found == std::end(kFunctions) ? nullptr : found->second;
}

void Hllapi::call(int function, char* data, int& length, int& position) {
  const Function wanted = find(function);
  if (wanted == nullptr) {
    position = kParameter;
    return;
  }
  Call values{data, length, position};
  position = (this->*wanted)(values);
}

/// Return the session that the data string selects. A blank or a null is for
/// the connected session.
char Hllapi::session_of(const Data& data) const {
  const char letter = data.letter({1, 1});
  return letter == ' ' || letter == '\0' ? connected_ : letter;
}

/// Return the text in the data string.
/// @return No value if the text has no length or no end.
std::optional<std::string_view> Hllapi::text_of(const Call& call) const {
  int length = call.length;
  if (options_.end_sign) {
    constexpr int kLongest = 32767;
    const char* const end = std::find(call.data, call.data + kLongest, options_.end);
    length = end == call.data + kLongest ? 0 : static_cast<int>(end - call.data);
  }
  return length > 0 ? std::optional(std::string_view(call.data, static_cast<std::size_t>(length))) : std::nullopt;
}

/// Get the screen of the connected session.
/// @return The return code. It is not 0 if there is no screen.
int Hllapi::look(ApiView& view) {
  if (connected_ == 0) {
    return kNotConnected;
  }
  ApiResult result = ApiResult::Ok;
  auto found = client_.look(connected_, &result);
  if (!found) {
    return result == ApiResult::Ok ? static_cast<int>(kSystemError) : hllapi_code_of(result);
  }
  view = std::move(*found);
  return kOk;
}

/// Return the code for the state of the keyboard.
int Hllapi::state_of(const ApiView& view) const {
  if (view.transferring || view.info.inhibit == Inhibit::Wait || view.info.inhibit == Inhibit::System) {
    return kBusy;
  }
  return view.info.inhibit == Inhibit::None ? kOk : kInhibited;
}

// ---------------------------------------------------------------------------
// The connection with a session

/// Use a session with the options for shared use.
int Hllapi::open(char session) {
  return hllapi_code_of(client_.send(ApiOperation::Open, session, static_cast<int>(options_.sharing), 0, 0, options_.key).result);
}

int Hllapi::connect(Call& call) {
  char session = call.data[0];
  auto found = client_.describe(session);
  if (!found && session >= 'a' && session <= 'z') {
    // The first 26 sessions have capital letters.
    session = static_cast<char>(session - 'a' + 'A');
    found = client_.describe(session);
  }
  if (!found || is_printer(found->type)) {
    return kNotConnected;
  }
  if (const int code = open(session); code != kOk) {
    return code;
  }
  if (connected_ != 0 && connected_ != session) {
    client_.send(ApiOperation::Close, connected_);
  }
  connected_ = session;
  if (options_.jump) {
    client_.press(session, {api_command(ApiCommand::Jump)});
  }
  ApiView view;
  const int code = look(view);
  return code == kOk ? state_of(view) : code;
}

int Hllapi::disconnect(Call&) {
  const char session = std::exchange(connected_, '\0');
  if (session == 0) {
    return kNotConnected;
  }
  client_.send(ApiOperation::Close, session);
  return kOk;
}

int Hllapi::set_options(Call& call) {
  const std::string_view text(call.data, static_cast<std::size_t>(std::max(call.length, 0)));
  return options_.set(text, call.length) ? kOk : kParameter;
}

int Hllapi::reset(Call&) {
  connected_ = 0;
  options_ = {};
  windows_.clear();
  for (const auto& [name, watch] : watches_) {
    if (watch.event != 0) {
      system_.close_event(watch.event);
    }
  }
  watches_.clear();
  for (const auto& [session, id] : devices_) {
    drop_requests(session);
  }
  devices_.clear();
  for (const auto& [address, size] : buffers_) {
    system_.release(address);
  }
  buffers_.clear();
  return hllapi_code_of(client_.send(ApiOperation::Leave).result);
}

// ---------------------------------------------------------------------------
// The keyboard

int Hllapi::send_key(Call& call) {
  if (connected_ == 0) {
    return kNotConnected;
  }
  const auto text = text_of(call);
  const auto session = client_.describe(connected_);
  if (!session) {
    return kNotConnected;
  }
  auto codes = text ? parse_mnemonics(*text, options_.escape, system_.code_page(), session->type == SessionType::DisplayVt)
                    : std::nullopt;
  if (!codes) {
    return kParameter;
  }
  if (options_.auto_reset) {
    codes->insert(codes->begin(), api_command(ApiCommand::ResetError));
  }
  constexpr auto kRetry = 4min;
  const ApiReply reply = options_.retry ? client_.press_all(connected_, std::move(*codes), kRetry)
                                        : client_.press(connected_, *codes);
  return hllapi_code_of(reply.result);
}

int Hllapi::wait(Call&) {
  using Waiting = HllapiOptions::Waiting;
  const std::optional<std::chrono::milliseconds> limit =
      options_.waiting == Waiting::None    ? std::optional(0ms)
      : options_.waiting == Waiting::Timed ? std::optional<std::chrono::milliseconds>(1min)
                                           : std::nullopt;
  int code = kOk;
  client_.wait(limit, [&] {
    ApiView view;
    code = look(view);
    code = code == kOk ? state_of(view) : code;
    return code != kBusy;
  });
  return code;
}

int Hllapi::reserve(Call&) {
  if (connected_ == 0) {
    return kNotConnected;
  }
  const ApiResult result = client_.send(ApiOperation::Hold, connected_, 1).result;
  return result == ApiResult::InUse ? static_cast<int>(kInhibited) : hllapi_code_of(result);
}

int Hllapi::release(Call&) {
  if (connected_ == 0) {
    return kNotConnected;
  }
  const ApiResult result = client_.send(ApiOperation::Hold, connected_, 0).result;
  return result == ApiResult::NoWatch ? static_cast<int>(kOk) : hllapi_code_of(result);
}

int Hllapi::set_cursor(Call& call) {
  if (connected_ == 0) {
    return kNotConnected;
  }
  return hllapi_code_of(client_.send(ApiOperation::Point, connected_, call.position - 1).result);
}

// ---------------------------------------------------------------------------
// Data about the sessions and the program

int Hllapi::query_sessions(Call& call) {
  auto sessions = client_.sessions();
  std::erase_if(sessions, [](const ApiSession& session) { return !session.permitted; });
  const int size = enhanced() ? 16 : 12;
  const int count = static_cast<int>(sessions.size());
  const int space = std::exchange(call.length, count);
  // The program must tell the correct length. A longer string is also good.
  if (space < count * size) {
    return kParameter;
  }
  char* at = call.data;
  for (const ApiSession& session : sessions) {
    Data data(at, enhanced());
    data.clear({1, 1}, static_cast<std::size_t>(size));
    data.set_letter({1, 1}, session.letter);
    data.set_text({2, 5}, session.name.empty() ? std::string(1, session.letter) : session.name, 8);
    data.set_letter({10, 13}, 'H');
    data.set_word({11, 15}, is_printer(session.type) ? 0 : session.rows * session.columns);
    at += size;
  }
  return kOk;
}

int Hllapi::query_session(Call& call) {
  if (call.length != (enhanced() ? 20 : 18)) {
    return kParameter;
  }
  Data data(call.data, enhanced());
  char letter = session_of(data);
  if (data.letter({1, 1}) == '*') {
    // The session that has the keyboard.
    for (const ApiSession& session : client_.sessions()) {
      if (const auto window = client_.window(session.letter); window && (window->flags & ApiWindow::kActive) != 0) {
        letter = session.letter;
      }
    }
  }
  ApiResult result = ApiResult::NoSession;
  const auto session = letter == 0 || letter == '*' ? std::nullopt : client_.describe(letter, &result);
  if (!session) {
    return letter == 0 ? static_cast<int>(kNotConnected) : hllapi_code_of(result);
  }
  const auto type = [&] {
    switch (session->type) {
      case SessionType::Display3270: return 'D';
      case SessionType::Printer3270: return 'E';
      case SessionType::Display5250: return 'F';
      case SessionType::Printer5250: return 'G';
      default: return 'H';
    }
  };
  constexpr char kExtendedAttributes = static_cast<char>(0x80);
  data.set_letter({1, 1}, letter);
  data.set_text({2, 5}, session->name.empty() ? std::string(1, letter) : session->name, 8);
  data.set_letter({10, 13}, type());
  data.set_letter({11, 14}, session->color ? kExtendedAttributes : '\0');
  data.set_word({12, 15}, session->rows);
  data.set_word({14, 17}, session->columns);
  data.set_word({16, 19}, session->code_page);
  return kOk;
}

int Hllapi::query_system(Call& call) {
  if (call.length < (enhanced() ? 36 : 35)) {
    return kParameter;
  }
  Data data(call.data, enhanced());
  data.clear({1, 1}, enhanced() ? 36 : 35);
  data.set_letter({1, 1}, '1');         // The version of the interface.
  data.set_text({2, 2}, "00", 2);       // Its level.
  data.set_letter({13, 13}, 'U');       // The hardware is not known.
  data.set_letter({14, 14}, 'P');       // The type of program.
  data.set_letter({32, 33}, 'U');       // The type of display is not known.
  return kOk;
}

int Hllapi::convert_position(Call& call) {
  const Data data(call.data, enhanced());
  const auto session = client_.describe(data.letter({1, 1}));
  if (!session) {
    return kBadSession;
  }
  const int columns = session->columns, size = session->rows * columns;
  switch (data.letter({2, 5})) {
    case 'P':
    case 'p':
      if (call.position < 1 || call.position > size) {
        call.length = 0;
        return 0;
      }
      call.length = (call.position - 1) / columns + 1;
      return (call.position - 1) % columns + 1;
    case 'R':
    case 'r': {
      const int row = call.length, column = call.position;
      const bool good = row >= 1 && row <= session->rows && column >= 1 && column <= columns;
      return good ? (row - 1) * columns + column : 0;
    }
    default: return kBadOption;
  }
}

// ---------------------------------------------------------------------------
// Events

/// Start a watch. The program can ask about its events, or get a message or
/// an event object.
/// @param option    The ApiWatch options, and for keys their number.
/// @param function  The number of the function, for the message.
int Hllapi::start_watch(Call& call, ApiWatch watch, int option, int function) {
  Data data(call.data, enhanced());
  const char session = session_of(data);
  if (session == 0) {
    return kNotConnected;
  }
  const bool is_close = watch == ApiWatch::Closing;
  const char mode = is_close ? (enhanced() || call.length >= 6 ? data.letter({6, 5}) : ' ') : data.letter({2, 5});
  const HllapiPlace window_place = is_close ? HllapiPlace{2, 9} : HllapiPlace{3, 9};
  const bool all_keys = option != 0;
  ApiNotice notice;
  Watch item;
  if (notice_) {
    notice = *notice_;
  } else if (mode == 'M') {
    item.task = next_task_++;
    notice = {ApiNotice::Kind::Message, data.value(window_place), system_.message(),
              static_cast<std::uint64_t>(item.task), static_cast<std::uint16_t>(function), {}};
  } else if (enhanced() && (mode == 'A' || is_close)) {
    HllapiSystem::Event event = system_.make_event();
    if (event.handle == 0) {
      return kSystemError;
    }
    item.event = event.handle;
    notice.kind = ApiNotice::Kind::Event;
    notice.event = std::move(event.name);
  }
  if (watch == ApiWatch::Keys) {
    constexpr int kSmallest = 32, kKeySize = 3;
    option = std::max(call.length, kSmallest) / kKeySize;
  }
  const int code = hllapi_code_of(client_.watch(session, watch, option, all_keys, notice));
  if (code != kOk) {
    if (item.event != 0) {
      system_.close_event(item.event);
    }
    return code;
  }
  forget_watch(session, watch);
  watches_[{session, watch}] = item;
  if (item.task != 0) {
    data.set_word(window_place, item.task);
  } else if (item.event != 0) {
    data.set_dword({9, 9}, item.event);
  }
  return kOk;
}

/// Return the events of a watch.
/// @param events  Gets the ApiChange values.
int Hllapi::query_watch(Call& call, ApiWatch watch, int& events) {
  const char session = session_of(Data(call.data, enhanced()));
  if (session == 0) {
    return kNotConnected;
  }
  const ApiReply reply = client_.send(ApiOperation::Events, session, static_cast<int>(watch));
  events = reply.number;
  if (const auto found = watches_.find({session, watch}); found != watches_.end() && found->second.event != 0) {
    system_.reset_event(found->second.event);
  }
  return hllapi_code_of(reply.result);
}

int Hllapi::stop_watch(Call& call, ApiWatch watch) {
  const char session = session_of(Data(call.data, enhanced()));
  if (session == 0) {
    return kNotConnected;
  }
  forget_watch(session, watch);
  return hllapi_code_of(client_.send(ApiOperation::Unwatch, session, static_cast<int>(watch)).result);
}

/// Close the event object of a watch.
void Hllapi::forget_watch(char session, ApiWatch watch) {
  const auto found = watches_.find({session, watch});
  if (found != watches_.end()) {
    if (found->second.event != 0) {
      system_.close_event(found->second.event);
    }
    watches_.erase(found);
  }
}

int Hllapi::start_updates(Call& call) {
  const Data data(call.data, enhanced());
  const char mode = data.letter({2, 5});
  switch (mode == 'A' || mode == 'M' ? data.letter({7, 13}) : mode) {
    case 'B': return start_watch(call, ApiWatch::Update, kScreenChange | kAreaChange, 23);
    case 'O': return start_watch(call, ApiWatch::Update, kAreaChange, 23);
    case 'P': return start_watch(call, ApiWatch::Update, kScreenChange, 23);
    case 'E': return start_watch(call, ApiWatch::Update, kPrintEnd, 23);
    default: return kParameter;
  }
}

int Hllapi::query_updates(Call& call) {
  int events = 0;
  const int code = query_watch(call, ApiWatch::Update, events);
  return code == kOk ? api_event_code(ApiWatch::Update, events) : code;
}

int Hllapi::stop_updates(Call& call) { return stop_watch(call, ApiWatch::Update); }

int Hllapi::start_close(Call& call) { return start_watch(call, ApiWatch::Closing, kCloseRequest, 41); }

int Hllapi::query_close(Call& call) {
  int events = 0;
  const int code = query_watch(call, ApiWatch::Closing, events);
  return code == kOk && events != 0 ? static_cast<int>(kEvent) : code;
}

int Hllapi::stop_close(Call& call) { return stop_watch(call, ApiWatch::Closing); }

int Hllapi::start_communication(Call& call) {
  const Data data(call.data, enhanced());
  const char mode = data.letter({2, 5});
  if ((mode == 'A' || mode == 'M' ? data.letter({7, 13}) : mode) != 'C') {
    return kParameter;
  }
  return start_watch(call, ApiWatch::Communication, kConnected | kDisconnected, 80);
}

int Hllapi::query_communication(Call& call) {
  int events = 0;
  const int code = query_watch(call, ApiWatch::Communication, events);
  return code == kOk ? api_event_code(ApiWatch::Communication, events) : code;
}

int Hllapi::stop_communication(Call& call) { return stop_watch(call, ApiWatch::Communication); }

/// Return true if a session has an event that the program did not read.
bool Hllapi::interrupted() {
  return std::ranges::any_of(watches_, [this](const auto& item) {
    return item.first.second == ApiWatch::Update &&
           client_.send(ApiOperation::Events, item.first.first, static_cast<int>(ApiWatch::Update), 1).number != 0;
  });
}

int Hllapi::pause(Call& call) {
  const auto time = std::chrono::milliseconds(500) * std::max(call.length, 0);
  bool event = false;
  client_.wait(time, [&] {
    event = options_.interrupt_pause && interrupted();
    return event;
  });
  return event ? kEvent : kOk;
}

int Hllapi::start_keys(Call& call) {
  const Data data(call.data, enhanced());
  const char mode = data.letter({2, 5});
  const char keys = mode == 'M' ? data.letter({7, 13}) : mode;
  if (keys != 'D' && keys != 'L') {
    return kParameter;
  }
  const int code = start_watch(call, ApiWatch::Keys, keys == 'L' ? 1 : 0, 50);
  if (const char session = session_of(data); code == kOk) {
    // The program decides about the keys, thus the keyboard is free again.
    client_.send(ApiOperation::Hold, session, 0);
  }
  return code;
}

int Hllapi::get_key(Call& call) {
  Data data(call.data, enhanced());
  const char session = session_of(data);
  if (session == 0) {
    return kNotConnected;
  }
  ApiReply reply;
  const bool wait = options_.waiting != HllapiOptions::Waiting::None;
  client_.wait(wait ? std::nullopt : std::optional(0ms), [&] {
    reply = client_.send(ApiOperation::NextKey, session);
    return reply.result != ApiResult::Empty;
  });
  if (reply.result != ApiResult::Ok) {
    return hllapi_code_of(reply.result);
  }
  const auto code = static_cast<std::uint32_t>(reply.number);
  const std::string name = mnemonic_of(code, options_.escape, system_.code_page());
  if (name.empty()) {
    return kUndefinedKey;
  }
  data.set_letter({2, 5}, name.size() == 1 ? 'A' : 'M');
  data.clear({3, 6}, 6);
  for (int i = 0; i < static_cast<int>(name.size()); ++i) {
    data.set_letter({3 + i, 6 + i}, name[static_cast<std::size_t>(i)]);
  }
  return reply.text.empty() ? kOk : kKeysLost;
}

int Hllapi::answer_key(Call& call) {
  const Data data(call.data, enhanced());
  const char session = session_of(data), answer = data.letter({2, 5});
  if (session == 0) {
    return kNotConnected;
  }
  if (answer != 'A' && answer != 'R') {
    return kParameter;
  }
  if (!watches_.contains({session, ApiWatch::Keys})) {
    return kNotStarted;
  }
  return answer == 'A' ? static_cast<int>(kOk) : hllapi_code_of(client_.send(ApiOperation::Beep, session).result);
}

int Hllapi::stop_keys(Call& call) { return stop_watch(call, ApiWatch::Keys); }

// ---------------------------------------------------------------------------
// Locks, file transfers, macros and windows

/// Lock a function for other programs, or unlock it.
int Hllapi::lock(Call& call, ApiLock lock) {
  const Data data(call.data, enhanced());
  const char session = session_of(data), action = data.letter({2, 5}), queue = data.letter({3, 6});
  if (session == 0) {
    return kNotConnected;
  }
  if (action != 'L' && action != 'U') {
    return kParameter;
  }
  const ApiResult result = client_.send(ApiOperation::Lock, session, static_cast<int>(lock), action == 'L' ? 1 : 0,
                                        queue == 'Q' ? 1 : 0).result;
  return result == ApiResult::InUse ? static_cast<int>(kLocked) : hllapi_code_of(result);
}

int Hllapi::lock_screen(Call& call) { return lock(call, ApiLock::Screen); }
int Hllapi::lock_window(Call& call) { return lock(call, ApiLock::Window); }

/// Return the code for a message of the transfer program of the host, for
/// example 3 for TRANS03 and 101 for INW0001.
static int code_of_message(const std::string& message) {
  for (const auto& [name, first] : {std::pair<const char*, int>{"TRANS", 0}, {"INW", 100}}) {
    if (const std::size_t place = message.find(name); place != std::string::npos) {
      const int number = std::atoi(message.c_str() + place + std::char_traits<char>::length(name));
      return number > 0 ? first + number : 0;
    }
  }
  return 0;
}

/// Move a file and wait for the end.
int Hllapi::transfer(Call& call, bool send) {
  const auto text = text_of(call);
  constexpr std::size_t kLongest = 255;
  if (!text || text->size() > kLongest) {
    return kParameter;
  }
  std::string command;
  for (const char c : *text) {
    append_utf8(command, system_.code_page().to_unicode(static_cast<std::uint8_t>(c)));
  }
  // The name of the host file can start with the letter of the session.
  char session = connected_;
  if (const std::size_t colon = command.find(" "); colon != std::string::npos) {
    const std::size_t start = command.find_first_not_of(' ', colon);
    if (start != std::string::npos && start + 1 < command.size() && command[start + 1] == ':') {
      session = command[start];
      session = session >= 'a' && session <= 'z' ? static_cast<char>(session - 32) : session;
      command.erase(start, 2);
    }
  }
  if (session == 0) {
    return kNotConnected;
  }
  const ApiResult result = client_.send(ApiOperation::Transfer, session, send ? 1 : 0, options_.timeout, 0, command).result;
  if (result != ApiResult::Ok) {
    return hllapi_code_of(result);
  }
  transfer_session_ = session;
  ApiProgress progress;
  client_.wait(std::nullopt, [&] {
    progress = client_.progress(session);
    return progress.state != ApiProgress::State::Running;
  });
  // The number in the message of the host is the return code.
  const int host_code = code_of_message(progress.message);
  switch (progress.state) {
    case ApiProgress::State::Complete: return host_code != 0 ? host_code : kTransferComplete;
    case ApiProgress::State::Failed: return host_code > kTransferComplete ? host_code : kSystemError;
    case ApiProgress::State::NoFile: return kInhibited;
    case ApiProgress::State::Cancelled: return kCancelled;
    case ApiProgress::State::None: return kSessionStopped;
    default: return kSystemError;
  }
}

int Hllapi::send_file(Call& call) { return transfer(call, true); }
int Hllapi::receive_file(Call& call) { return transfer(call, false); }

int Hllapi::cancel_file(Call& call) {
  const char session = session_of(Data(call.data, enhanced()));
  return session == 0 ? static_cast<int>(kNotConnected)
                      : hllapi_code_of(client_.send(ApiOperation::CancelTransfer, session).result);
}

int Hllapi::play_macro(Call& call) {
  if (connected_ == 0) {
    return kNotConnected;
  }
  const std::string name = Data(call.data, enhanced()).text({3, 3}, call.length);
  std::string utf8;
  for (const char c : name) {
    append_utf8(utf8, system_.code_page().to_unicode(static_cast<std::uint8_t>(c)));
  }
  if (utf8.empty()) {
    return kParameter;
  }
  const ApiResult result = client_.send(ApiOperation::Play, connected_, 0, 0, 0, utf8).result;
  return result == ApiResult::NotFound ? static_cast<int>(kSystemError) : hllapi_code_of(result);
}

int Hllapi::connect_window(Call& call) {
  const char session = call.data[0];
  const auto found = client_.describe(session);
  if (!found) {
    return kNotConnected;
  }
  if (std::ranges::count(windows_, session) == 0) {
    windows_.push_back(session);
  }
  return kOk;
}

int Hllapi::disconnect_window(Call& call) {
  return std::erase(windows_, session_of(Data(call.data, enhanced()))) > 0 ? kOk : kNotConnected;
}

int Hllapi::query_window_place(Call& call) {
  Data data(call.data, enhanced());
  const char session = session_of(data);
  if (std::ranges::count(windows_, session) == 0) {
    return kNotConnected;
  }
  ApiResult result = ApiResult::Ok;
  const auto window = client_.window(session, &result);
  if (!window) {
    return hllapi_code_of(result);
  }
  data.set_dword({2, 5}, static_cast<std::uint32_t>(window->x));
  data.set_dword({6, 9}, static_cast<std::uint32_t>(window->y + window->height));
  data.set_dword({10, 13}, static_cast<std::uint32_t>(window->x + window->width));
  data.set_dword({14, 17}, static_cast<std::uint32_t>(window->y));
  return kOk;
}

int Hllapi::window_status(Call& call) {
  enum : char { kSet = 1, kQuery = 2, kExtended = 3 };
  Data data(call.data, enhanced());
  const char session = session_of(data), option = data.letter({2, 5});
  if (std::ranges::count(windows_, session) == 0) {
    return kNotConnected;
  }
  if (option < kSet || option > kExtended || call.length < (enhanced() ? 24 : 16)) {
    return kParameter;
  }
  constexpr HllapiPlace kFlags = {3, 7}, kX = {5, 9}, kY = {7, 13}, kWidth = {9, 17}, kHeight = {11, 21},
                        kWindow = {13, 25};
  const auto place = [&](HllapiPlace at) {
    return enhanced() ? static_cast<int>(data.dword(at)) : static_cast<int>(static_cast<std::int16_t>(data.word(at)));
  };
  if (option == kSet) {
    ApiWindow window;
    window.flags = data.word(kFlags);
    window.x = place(kX);
    window.y = place(kY);
    window.width = place(kWidth);
    window.height = place(kHeight);
    const bool has_window = call.length >= (enhanced() ? 28 : 16);
    window.behind = has_window ? data.dword(kWindow) : 0;
    return hllapi_code_of(client_.set_window(session, window));
  }
  ApiResult result = ApiResult::Ok;
  const auto window = client_.window(session, &result);
  if (!window) {
    return hllapi_code_of(result);
  }
  data.set_word(kFlags, window->flags);
  if (option == kQuery) {
    data.set_value(kX, static_cast<std::uint32_t>(window->x));
    data.set_value(kY, static_cast<std::uint32_t>(window->y));
    data.set_value(kWidth, static_cast<std::uint32_t>(window->width));
    data.set_value(kHeight, static_cast<std::uint32_t>(window->height));
    if (call.length >= (enhanced() ? 28 : 16)) {
      data.set_dword(kWindow, static_cast<std::uint32_t>(window->window));
    }
    return kOk;
  }
  data.set_word({5, 9}, window->font_width);
  data.set_word({7, 11}, window->font_height);
  data.set_word({13, 17}, window->first_row);
  data.set_word({15, 19}, window->first_column);
  if (call.length >= (enhanced() ? 24 : 20)) {
    data.set_dword({17, 21}, static_cast<std::uint32_t>(window->window));
  }
  return kOk;
}

/// Set a name of the window, or the usual one.
/// @param longest  The largest number of characters.
int Hllapi::rename(Call& call, ApiName name, int longest) {
  enum : char { kSet = 1, kReset = 2 };
  const Data data(call.data, enhanced());
  const char session = session_of(data), option = data.letter({2, 5});
  if (std::ranges::count(windows_, session) == 0) {
    return kNotConnected;
  }
  if (option != kSet && option != kReset) {
    return kParameter;
  }
  std::string text;
  if (option == kSet) {
    for (const char c : data.text({3, 6}, call.length).substr(0, static_cast<std::size_t>(longest))) {
      append_utf8(text, system_.code_page().to_unicode(static_cast<std::uint8_t>(c)));
    }
    if (text.empty()) {
      return kParameter;
    }
  }
  return hllapi_code_of(client_.send(ApiOperation::Rename, session, static_cast<int>(name), 0, 0, text).result);
}

int Hllapi::rename_task(Call& call) { return rename(call, ApiName::TaskList, 60); }
int Hllapi::rename_window(Call& call) { return rename(call, ApiName::Window, 60); }

}  // namespace openpcomm
