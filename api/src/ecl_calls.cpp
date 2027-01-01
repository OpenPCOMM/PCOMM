// SPDX-License-Identifier: AGPL-3.0-only
#include "../sdk/ecl_calls.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <utility>

#include "openpcomm/ecl_system.h"
#include "openpcomm/host_access.h"
#include "openpcomm/utf8.h"

using namespace openpcomm;

struct EclLink : HostLink {
  explicit EclLink(char letter) : HostLink(EclSystem::get().transport(), EclSystem::get().new_client()) { select(letter); }
};
struct EclPicture {
  std::shared_ptr<const ApiView> view;
};
struct EclScreen {
  ScreenDescription description;
};

namespace {

// ---------------------------------------------------------------------------
// Errors and texts

static_assert(static_cast<int>(ApiResult::NoSession) == ECL_NO_SESSION &&
              static_cast<int>(ApiResult::BadPosition) == ECL_BAD_POSITION &&
              static_cast<int>(ApiResult::BadParameter) == ECL_BAD_PARAMETER &&
              static_cast<int>(ApiResult::InUse) == ECL_IN_USE);

/// Copy a text and end it with a zero byte.
template <std::size_t kSize>
void copy_text(const Bytes& text, char (&out)[kSize]) {
  const std::size_t length = std::min(text.size(), kSize - 1);
  std::copy_n(text.begin(), length, out);
  out[length] = '\0';
}

/// Return characters in the code page of the program.
Bytes to_bytes_of_program(std::u32string_view text) {
  Bytes out;
  for (const char32_t character : text) {
    EclSystem::get().code_page().append(out, character);
  }
  return out;
}

/// Return a text of the program as characters.
std::u32string characters_of(const char* text) {
  std::u32string out;
  for (const char* at = text; at != nullptr && *at != '\0'; ++at) {
    out += EclSystem::get().code_page().to_unicode(static_cast<std::uint8_t>(*at));
  }
  return out;
}

/// Return a text of the program as UTF-8.
std::string to_utf8(const char* text) {
  std::string out;
  for (const char32_t character : characters_of(text)) {
    append_utf8(out, character);
  }
  return out;
}

/// Return UTF-8 text in the code page of the program.
Bytes from_utf8(std::string_view text) {
  std::u32string out;
  while (!text.empty()) {
    out += take_utf8(text);
  }
  return to_bytes_of_program(out);
}

/// Do a function and write its error for the program.
/// @return 0, or the number of the error.
template <typename Function>
int guard(EclError* error, Function function) {
  error->number = 0;
  error->text[0] = '\0';
  try {
    function();
  } catch (const HostAccessError& failure) {
    error->number = static_cast<int>(failure.result());
    copy_text(from_utf8(failure.what()), error->text);
  } catch (const std::exception&) {
    error->number = static_cast<int>(ApiResult::Failed);
    std::strcpy(error->text, "There is not sufficient memory.");
  }
  return error->number;
}

// ---------------------------------------------------------------------------
// Marks

/// Return a function that looks for a mark on a screen.
HostLink::Condition condition_of(const EclMark& mark) {
  const int row = mark.row, column = mark.column;
  switch (mark.kind) {
    case ECL_CURSOR: return [=](const ApiView& now) { return position_of(now, row, column) == now.cursor; };
    case ECL_ATTRIBUTE:
      return [=](const ApiView& now) {
        return has_code(now, position_of(now, row, column).value_or(-1), static_cast<std::uint8_t>(mark.code),
                        static_cast<std::uint8_t>(mark.mask), static_cast<HostPlane>(mark.plane));
      };
    case ECL_SCREEN:
      return [screen = mark.screen->description](const ApiView& now) { return screen.matches(now); };
    case ECL_READY: return [](const ApiView& now) { return now.info.inhibit == Inhibit::None; };
    case ECL_SYSTEM: return [](const ApiView& now) { return now.info.inhibit != Inhibit::NotConnected; };
    case ECL_APPLICATION: return is_application_ready;
    case ECL_TRANSITION:
      return [first = std::optional<Inhibit>()](const ApiView& now) mutable {
        first = first.value_or(now.info.inhibit);
        return now.info.inhibit != *first;
      };
    default: {
      EclScreen screen;
      eclAddMark(&screen, &mark);
      return [screen](const ApiView& now) { return screen.description.matches(now); };
    }
  }
}

// ---------------------------------------------------------------------------
// Events

/// A source of events. It looks for new events when the system asks.
class Source {
 public:
  using Fire = std::function<int(const EclEvent&)>;

  virtual ~Source() = default;
  /// Send the new events.
  /// @return False if there can be no more events.
  virtual bool poll(const Fire& fire) = 0;
};

/// A source that reads the events of one session.
class SessionSource : public Source {
 public:
  SessionSource(char letter, ApiWatch watch, int changes)
      : watch_(EclSystem::get().transport(), EclSystem::get().new_client(), letter, watch, changes) {}

  bool poll(const Fire& fire) final {
    while (const auto event = watch_.next()) {
      tell(*event, fire);
    }
    return !watch_.ended();
  }

 protected:
  /// Send one event.
  virtual void tell(const HostWatch::Event& event, const Fire& fire) = 0;

  HostWatch watch_;
};

/// The connection to the host.
class ConnectionSource final : public SessionSource {
 public:
  explicit ConnectionSource(char letter) : SessionSource(letter, ApiWatch::Communication, kConnected | kDisconnected) {}

 private:
  void tell(const HostWatch::Event& event, const Fire& fire) override {
    fire({ECL_EVENT, (event.changes & kConnected) != 0, 0, 0, nullptr});
  }
};

/// The information line.
class LineSource final : public SessionSource {
 public:
  explicit LineSource(char letter) : SessionSource(letter, ApiWatch::Update, kAreaChange) {}

 private:
  void tell(const HostWatch::Event&, const Fire& fire) override { fire({ECL_EVENT, 0, 0, 0, nullptr}); }
};

/// The screen, with the part that changed.
class ScreenSource final : public SessionSource {
 public:
  explicit ScreenSource(char letter) : SessionSource(letter, ApiWatch::Update, kScreenChange | kScreenByHost), link_(letter), last_(link_.view()) {}

 private:
  void tell(const HostWatch::Event& event, const Fire& fire) override {
    constexpr int kUser = 1, kHost = 2;
    ApiView now = link_.view();
    int first = 0, last = now.size() - 1;
    if (now.size() == last_.size()) {
      const auto place = [&](int position) { return static_cast<std::size_t>(position); };
      while (first < last && now.cells[place(first)] == last_.cells[place(first)]) {
        ++first;
      }
      while (last > first && now.cells[place(last)] == last_.cells[place(last)]) {
        --last;
      }
    }
    last_ = std::move(now);
    fire({ECL_EVENT, (event.changes & kScreenByHost) != 0 ? kHost : kUser, first, last, nullptr});
  }

  EclLink link_;
  ApiView last_;
};

/// The keys of the user. The program can discard each key.
class KeySource final : public SessionSource {
 public:
  explicit KeySource(char letter) : SessionSource(letter, ApiWatch::Keys, kMostKeys) {}

 private:
  static constexpr int kMostKeys = 1000;

  void tell(const HostWatch::Event& event, const Fire& fire) override {
    const Bytes name = from_utf8(host_key_name(event.key));
    const std::string text(name.begin(), name.end());
    if (fire({ECL_EVENT, (event.key & kApiKey) != 0, 0, 0, text.c_str()}) == 0) {
      watch_.pass(event);
    }
  }
};

/// The sessions that start and stop.
class SessionsSource final : public Source {
 public:
  bool poll(const Fire& fire) override {
    const std::string now = letters();
    tell(now, known_, true, fire);
    tell(known_, now, false, fire);
    known_ = now;
    return true;
  }

 private:
  static std::string letters() {
    char out[27];
    eclSessions(out);
    return out;
  }
  /// Send an event for each letter that is only in the first text.
  static void tell(const std::string& all, const std::string& other, bool started, const Fire& fire) {
    for (const char letter : all) {
      if (other.find(letter) == std::string::npos) {
        fire({ECL_EVENT, letter, started, 0, nullptr});
      }
    }
  }

  std::string known_ = letters();
};

/// A screen that a program knows.
class MatchSource final : public Source {
 public:
  MatchSource(char letter, ScreenDescription screen) : link_(letter), screen_(std::move(screen)) {}

  bool poll(const Fire& fire) override {
    if (!link_.is_active()) {
      return false;
    }
    const bool matches = screen_.matches(link_.view());
    // Only a new screen is an event.
    if (!std::exchange(found_, matches) && matches) {
      fire({ECL_EVENT, 0, 0, 0, nullptr});
    }
    return true;
  }

 private:
  EclLink link_;
  ScreenDescription screen_;
  bool found_ = false;
};

/// Sends the events of a source to the program, until one of them stops.
class EventLoop {
 public:
  EventLoop(std::unique_ptr<Source> source, EclCallback callback, void* context)
      : source_(std::move(source)), callback_(callback), context_(context) {}

  /// Look for events one time.
  /// @return False at the end.
  bool step() {
    EclError error;
    bool more = false;
    guard(&error, [&] {
      more = !ended_ && source_->poll([this](const EclEvent& event) { return ended_ ? 0 : callback_(context_, &event); });
    });
    if (error.number != 0 && error.number != static_cast<int>(ApiResult::Closed) && !ended_) {
      send({ECL_ERROR, error.number, 0, 0, error.text});
    }
    if (!more) {
      end();
    }
    return more;
  }
  /// Send the last event, if the program does not have it.
  void end() {
    if (!ended_.exchange(true)) {
      send({ECL_STOP, 0, 0, 0, nullptr});
    }
  }

 private:
  void send(const EclEvent& event) const { callback_(context_, &event); }

  std::unique_ptr<Source> source_;
  EclCallback callback_;
  void* context_;
  std::atomic<bool> ended_{false};
};

/// Make a source of events.
std::unique_ptr<Source> make_source(EclLink* link, int source, const EclScreen* screen) {
  switch (source) {
    case ECL_WATCH_CONNECTION: return std::make_unique<ConnectionSource>(link->letter());
    case ECL_WATCH_SESSIONS: return std::make_unique<SessionsSource>();
    case ECL_WATCH_LINE: return std::make_unique<LineSource>(link->letter());
    case ECL_WATCH_SCREEN: return std::make_unique<ScreenSource>(link->letter());
    case ECL_WATCH_KEYS: return std::make_unique<KeySource>(link->letter());
    default: return std::make_unique<MatchSource>(link->letter(), screen->description);
  }
}

}  // namespace

struct EclWatch {
  std::shared_ptr<EventLoop> loop;  ///< The thread has it too.
  std::unique_ptr<EclTask> task;
};

// ---------------------------------------------------------------------------
// The sessions

int eclSessions(char letters[27]) {
  int count = 0;
  for (const ApiSession& session : ApiClient(EclSystem::get().transport(), EclSystem::get().new_client()).sessions()) {
    if (session.permitted && count < 26) {
      letters[count++] = session.letter;
    }
  }
  letters[count] = '\0';
  return count;
}

int eclStart(const char* parameters, EclError* error) {
  guard(error, [&] {
    EclSystem::get().start_emulator();
    ApiClient client(EclSystem::get().transport(), EclSystem::get().new_client());
    // The C++ classes use double quotation marks.
    std::string text = to_utf8(parameters);
    std::ranges::replace(text, '"', '\'');
    start_session(client, text);
  });
  // For the C++ classes, a letter that is not free is not correct.
  error->number = error->number == ECL_IN_USE ? ECL_NO_SESSION : error->number;
  return error->number;
}

int eclStop(char letter, const char* parameters, EclError* error) {
  return guard(error, [&] {
    ApiClient client(EclSystem::get().transport(), EclSystem::get().new_client());
    stop_session(client, letter, to_utf8(parameters));
  });
}

// ---------------------------------------------------------------------------
// One session

int eclOpen(char letter, EclLink** link, EclError* error) {
  return guard(error, [&] { *link = new EclLink(letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 32) : letter); });
}
void eclClose(EclLink* link) { delete link; }

/// Return the bits of the information line. Their places are from the public
/// manual.
static unsigned int flags_of(const ApiSession& session, const ApiView& view) {
  enum : unsigned {
    kAlphanumeric = 1u << 31, kUpperShift = 1u << 26, kNumeric = 1u << 25, kCapsLock = 1u << 24, kInsert = 1u << 23,
    kConnectionError = 1u << 22, kMessage = 1u << 21,
  };
  constexpr int kCaps = 1, kShift = 4;
  const auto bit = [](bool on, unsigned value) { return on ? value : 0u; };
  const bool numeric = is_numeric(view);
  return bit(!numeric, kAlphanumeric) | bit(numeric, kNumeric) | bit((session.key_locks & kShift) != 0, kUpperShift) |
         bit((session.key_locks & kCaps) != 0, kCapsLock) | bit(view.info.insert, kInsert) |
         bit(view.info.inhibit == Inhibit::NotConnected, kConnectionError) | bit(view.info.message_waiting, kMessage) |
         static_cast<unsigned>(inhibit_of(view.info));
}

void eclDescribe(EclLink* link, EclSession* session) {
  *session = {};
  EclError unused;
  guard(&unused, [&] {
    const ApiSession now = link->session();
    session->started = link->is_active();
    if (session->started == 0) {
      return;
    }
    switch (now.type) {
      case SessionType::Display3270: session->type = ECL_3270_DISPLAY; break;
      case SessionType::Printer3270: session->type = ECL_3270_PRINTER; break;
      case SessionType::Display5250: session->type = ECL_5250_DISPLAY; break;
      case SessionType::Printer5250: session->type = ECL_5250_PRINTER; break;
      case SessionType::DisplayVt: session->type = ECL_VT; break;
    }
    session->code_page = now.code_page;
    session->connected = now.connected;
    session->enabled = now.permitted;
    session->flags = flags_of(now, link->view());
  });
}

int eclConnect(EclLink* link, int connect, EclError* error) {
  return guard(error, [&] { link->connect(connect != 0); });
}
int eclPoint(EclLink* link, int position, EclError* error) {
  return guard(error, [&] { link->point(position); });
}
int eclKeys(EclLink* link, const char* keys, EclError* error) {
  return guard(error, [&] { link->send_keys(to_utf8(keys)); });
}
int eclWrite(EclLink* link, const char* text, int position, EclError* error) {
  return guard(error, [&] { link->write(to_utf8(text), position); });
}
int eclFill(EclLink* link, const char* text, int position, int length, EclError* error) {
  return guard(error, [&] { link->fill(characters_of(text), position, length); });
}

int eclWait(EclLink* link, const EclMark* mark, int present, int time, int ready, int* found, EclError* error) {
  return guard(error, [&] {
    const auto is_there = condition_of(*mark);
    const auto limit = time < 0 ? HostLink::Time() : std::chrono::milliseconds(time);
    *found = link->wait([&](const ApiView& now) { return is_there(now) == (present != 0); }, limit, ready != 0);
  });
}

int eclTransfer(EclLink* link, int send, const char* local, const char* host, const char* options, int* code,
                EclError* error) {
  return guard(error, [&] { *code = link->transfer(send != 0, to_utf8(local), to_utf8(host), to_utf8(options)); });
}

int eclGetWindow(EclLink* link, EclWindow* window, EclError* error) {
  return guard(error, [&] {
    const ApiWindow now = link->window();
    *window = {now.flags, now.x, now.y, now.width, now.height, {}};
    copy_text(from_utf8(now.title), window->title);
  });
}
int eclSetWindow(EclLink* link, const EclWindow* window, EclError* error) {
  return guard(error, [&] {
    ApiWindow next;
    next.flags = window->flags;
    next.x = window->x;
    next.y = window->y;
    next.width = window->width;
    next.height = window->height;
    link->set_window(next);
  });
}
int eclSetTitle(EclLink* link, const char* title, EclError* error) {
  return guard(error, [&] { link->rename(to_utf8(title)); });
}

// ---------------------------------------------------------------------------
// The screen

int eclTake(EclLink* link, EclPicture** picture, EclError* error) {
  return guard(error, [&] { *picture = new EclPicture{std::make_shared<const ApiView>(link->view())}; });
}
EclPicture* eclShare(EclPicture* picture) { return picture == nullptr ? nullptr : new EclPicture(*picture); }
void eclDrop(EclPicture* picture) { delete picture; }

void eclLook(const EclPicture* picture, EclPictureState* state) {
  const ApiView& view = *picture->view;
  *state = {view.rows(), view.columns(), view.cursor, static_cast<int>(view.fields.size())};
}

void eclField(const EclPicture* picture, int index, EclFieldState* field) {
  const ApiField& from = picture->view->fields[static_cast<std::size_t>(index)];
  *field = {from.start, from.length, from.attribute, from.modified, from.is_protected, from.numeric, from.bright, from.pen,
            from.hidden};
}
int eclFieldAt(const EclPicture* picture, int position) { return picture->view->field_at(position); }

void eclRead(const EclPicture* picture, int plane, int start, int length, char* out) {
  const ApiView& view = *picture->view;
  const PcCodePage& page = EclSystem::get().code_page();
  const auto code_of = [&](const ApiCell& cell) -> std::uint8_t {
    switch (plane) {
      case ECL_COLOR_PLANE: return color_code(cell);
      case ECL_FIELD_PLANE: return cell.attribute;
      case ECL_EXTENDED_PLANE: return extended_code(view, cell);
      case ECL_TEXT_PLANE:
      case ECL_RAW_TEXT_PLANE: {
        const bool raw_empty = plane == ECL_RAW_TEXT_PLANE && !cell.is(ApiCell::kIsAttribute);
        Bytes text;
        page.append(text, cell.character != 0 ? cell.character : raw_empty ? U'\0' : U' ');
        return text.front();
      }
      default: return 0;
    }
  };
  for (int i = 0; i < length; ++i) {
    out[i] = static_cast<char>(code_of(view.cells[static_cast<std::size_t>((start + i) % view.size())]));
  }
}

int eclFind(const EclPicture* picture, const char* text, int start, int back, int any_case) {
  return find_text(*picture->view, characters_of(text), start, back != 0, any_case != 0).value_or(-1);
}

// ---------------------------------------------------------------------------
// The description of a screen

EclScreen* eclNewScreen() { return new EclScreen; }
void eclDeleteScreen(EclScreen* screen) { delete screen; }
void eclClearScreen(EclScreen* screen) { screen->description.clear(); }

void eclAddMark(EclScreen* screen, const EclMark* mark) {
  ScreenDescription& out = screen->description;
  const bool any_case = mark->any_case != 0;
  switch (mark->kind) {
    case ECL_CURSOR: out.set_cursor(mark->row, mark->column); break;
    case ECL_TEXT: out.add_text(characters_of(mark->text), mark->row, mark->column, any_case); break;
    case ECL_AREA_TEXT:
      out.add_text(characters_of(mark->text), HostArea{mark->row, mark->column, mark->bottom, mark->right}, any_case);
      break;
    case ECL_ATTRIBUTE:
      out.add_attribute(static_cast<std::uint8_t>(mark->code), mark->row, mark->column, static_cast<HostPlane>(mark->plane));
      break;
    case ECL_READY: out.set_ready(mark->row != 0); break;
    case ECL_FIELDS: out.set_fields(mark->row); break;
    case ECL_INPUT_FIELDS: out.set_input_fields(mark->row); break;
    default: break;
  }
}

int eclMatches(EclLink* link, const EclScreen* screen, int* found, EclError* error) {
  return guard(error, [&] { *found = screen->description.matches(link->view()); });
}

// ---------------------------------------------------------------------------
// The events

int eclWatch(EclLink* link, int source, const EclScreen* screen, EclCallback callback, void* context, EclWatch** watch,
             EclError* error) {
  return guard(error, [&] {
    auto out = std::make_unique<EclWatch>();
    out->loop = std::make_shared<EventLoop>(make_source(link, source, screen), callback, context);
    out->task = EclSystem::get().repeat([loop = out->loop] { return loop->step(); });
    *watch = out.release();
  });
}

void eclUnwatch(EclWatch* watch) {
  if (watch != nullptr) {
    const auto loop = watch->loop;
    delete watch;  // This waits for the thread.
    loop->end();
  }
}
