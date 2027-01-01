// SPDX-License-Identifier: AGPL-3.0-only
#ifdef _WIN32

#include "dde_server.h"

#include <dde.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <deque>
#include <optional>
#include <utility>

#include "app.h"
#include "openpcomm/ascii.h"
#include "openpcomm/dde_topic.h"
#include "openpcomm/windows_channel.h"
#include "program_menu.h"
#include "session_frame.h"

namespace openpcomm {

namespace {

using namespace std::chrono_literals;

constexpr const char* kWindowClass = "OpenPCOMM.Dde";
constexpr UINT_PTR kTimer = 1;
constexpr UINT kTick = 50;  ///< The time between two looks at the events, in milliseconds.

// The flags at the start of the shared data. The format comes after them.
constexpr WORD kResponse = 1 << 12, kRelease = 1 << 13, kDeferred = 1 << 14, kAckRequest = 1 << 15;
constexpr std::size_t kHeaderSize = 4;
constexpr WORD kPositive = 0x8000;  ///< The bit for a positive answer.

/// Return the text of an atom, or an empty text.
std::string name_of(ATOM atom) {
  char text[256] = "";
  return atom != 0 && GlobalGetAtomNameA(atom, text, sizeof text) != 0 ? text : std::string();
}

/// Memory that a different program can use.
class SharedMemory {
 public:
  explicit SharedMemory(HGLOBAL handle)
      : handle_(handle), data_(handle == nullptr ? nullptr : static_cast<std::uint8_t*>(GlobalLock(handle))) {}
  ~SharedMemory() {
    if (data_ != nullptr) {
      GlobalUnlock(handle_);
    }
  }
  SharedMemory(const SharedMemory&) = delete;
  SharedMemory& operator=(const SharedMemory&) = delete;

  ByteView view() const { return data_ == nullptr ? ByteView() : ByteView(data_, GlobalSize(handle_)); }
  std::uint8_t* data() { return data_; }

 private:
  HGLOBAL handle_;
  std::uint8_t* data_;
};

/// The start of the data of a message.
struct Header {
  WORD flags = 0;
  WORD format = 0;
};

/// Read shared data.
/// @param rest  Gets the data after the header.
/// @return No value if there is not sufficient data.
std::optional<Header> read_header(const SharedMemory& memory, ByteView& rest) {
  const ByteView all = memory.view();
  if (all.size() < kHeaderSize) {
    return std::nullopt;
  }
  Header out;
  std::memcpy(&out, all.data(), sizeof out);
  rest = all.subspan(kHeaderSize);
  return out;
}

/// Make shared data.
/// @return A null pointer if there is no memory.
HGLOBAL make_shared(const Header& header, ByteView data) {
  const HGLOBAL out = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, kHeaderSize + data.size());
  if (SharedMemory memory(out); memory.data() != nullptr) {
    std::memcpy(memory.data(), &header, sizeof header);
    std::ranges::copy(data, memory.data() + kHeaderSize);
    return out;
  }
  return nullptr;
}

/// A part of memory that has a name.
class NamedMemory {
 public:
  NamedMemory(const std::string& name, DWORD access) : mapping_(OpenFileMappingA(access, FALSE, name.c_str())) {
    if (mapping_ != nullptr) {
      data_ = static_cast<std::uint8_t*>(MapViewOfFile(mapping_, access, 0, 0, 0));
    }
  }
  ~NamedMemory() {
    if (data_ != nullptr) {
      UnmapViewOfFile(data_);
    }
    if (mapping_ != nullptr) {
      CloseHandle(mapping_);
    }
  }
  NamedMemory(const NamedMemory&) = delete;
  NamedMemory& operator=(const NamedMemory&) = delete;

  /// Return the start, or a null pointer if the memory is smaller.
  std::uint8_t* data(std::size_t size) const {
    MEMORY_BASIC_INFORMATION info{};
    return data_ != nullptr && VirtualQuery(data_, &info, sizeof info) != 0 && info.RegionSize >= size ? data_ : nullptr;
  }

 private:
  HANDLE mapping_;
  std::uint8_t* data_ = nullptr;
};

}  // namespace

// ---------------------------------------------------------------------------
// The system

/// Gives the requests of the conversations to the service. The conversations
/// operate in the thread of the sessions, thus nothing can wait.
class DdeServerSystem final : public DdeSystem, private ApiTransport {
 public:
  explicit DdeServerSystem(SessionService& service) : service_(service) {}

  ApiTransport& transport() override { return *this; }
  std::uint64_t new_client() override { return next_client(); }
  const PcCodePage& code_page() override { return program_code_page(); }
  std::optional<Bytes> read_shared(const std::string& name, std::size_t size) override {
    const NamedMemory memory(name, FILE_MAP_READ);
    const std::uint8_t* const data = memory.data(size);
    return data == nullptr ? std::nullopt : std::optional(Bytes(data, data + size));
  }
  bool write_shared(const std::string& name, ByteView bytes) override {
    const NamedMemory memory(name, FILE_MAP_WRITE);
    std::uint8_t* const data = memory.data(bytes.size());
    if (data != nullptr) {
      std::ranges::copy(bytes, data);
    }
    return data != nullptr;
  }

 private:
  std::optional<Bytes> call(const Bytes& data) override {
    const auto request = from_bytes<ApiRequest>(data);
    return request ? std::optional(to_bytes(service_.answer(*request))) : std::nullopt;
  }
  void sleep(std::chrono::milliseconds) override {}
  Clock::time_point now() override { return Clock::now(); }
  bool stopped() override { return true; }

  SessionService& service_;
};

// ---------------------------------------------------------------------------
// The window

DdeWindow::~DdeWindow() {
  if (window_ != nullptr) {
    SetWindowLongPtrA(window_, GWLP_USERDATA, 0);
    DestroyWindow(window_);
  }
}

bool DdeWindow::create() {
  WNDCLASSA type{};
  type.lpfnWndProc = window_proc;
  type.hInstance = AfxGetInstanceHandle();
  type.lpszClassName = kWindowClass;
  RegisterClassA(&type);  // It can have the class already.
  // The window must be at the top level, because other programs look for it.
  window_ = CreateWindowExA(0, kWindowClass, "", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, type.hInstance, nullptr);
  if (window_ != nullptr) {
    SetWindowLongPtrA(window_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  }
  return window_ != nullptr;
}

LRESULT CALLBACK DdeWindow::window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  auto* const object = reinterpret_cast<DdeWindow*>(GetWindowLongPtrA(window, GWLP_USERDATA));
  return object == nullptr ? DefWindowProcA(window, message, wparam, lparam) : object->on_message(message, wparam, lparam);
}

// ---------------------------------------------------------------------------
// A conversation

/// Moves the messages of one conversation to its topic.
class DdeConversation final : public DdeWindow {
 public:
  /// @param client  The window of the program.
  /// @param name    The topic, if only one program can use it. If not, an
  ///                empty text.
  DdeConversation(HWND client, std::unique_ptr<DdeTopic> topic, std::string name)
      : client_(client), topic_(std::move(topic)), name_(std::move(name)) {}
  ~DdeConversation() override;

  /// Accept the conversation.
  /// @return False if there is an error.
  bool start(const std::string& application, const std::string& topic);
  /// Look for events.
  void poll();
  /// Return true if the object has no more function.
  bool done() const { return done_ || !IsWindow(client_); }
  const std::string& name() const { return name_; }

 private:
  /// A message that waits for the end of the last one.
  struct Message {
    UINT message;
    LPARAM parameter;
  };

  LRESULT on_message(UINT message, WPARAM wparam, LPARAM lparam) override;
  void perform(const Message& message);
  void request(UINT format, ATOM item);
  void poke(HGLOBAL data, ATOM item);
  void advise(HGLOBAL options, ATOM item);
  void execute(HGLOBAL command);
  void answered(WORD status, ATOM item);
  void finish(int code);
  void answer(UINT message, int code, UINT_PTR item);
  void send(const DdeNotice& notice);
  bool post(UINT message, UINT_PTR low, UINT_PTR high);
  void end();

  HWND client_;
  std::unique_ptr<DdeTopic> topic_;  ///< A null pointer after the end.
  std::string name_;
  std::deque<Message> waiting_;
  std::optional<Message> active_;  ///< The command or the data without an answer.
  std::map<std::string, HGLOBAL> sent_;  ///< The data of the notices that the program must answer.
  std::optional<ApiTransport::Clock::time_point> end_;  ///< The time of the last message to the program.
  bool done_ = false;
};

DdeConversation::~DdeConversation() {
  if (topic_ && IsWindow(client_)) {
    PostMessageA(client_, WM_DDE_TERMINATE, reinterpret_cast<WPARAM>(handle()), 0);
  }
}

bool DdeConversation::start(const std::string& application, const std::string& topic) {
  if (!create()) {
    return false;
  }
  // The program deletes the two atoms.
  const ATOM first = GlobalAddAtomA(application.c_str()), second = GlobalAddAtomA(topic.c_str());
  SendMessageA(client_, WM_DDE_ACK, reinterpret_cast<WPARAM>(handle()), MAKELPARAM(first, second));
  return true;
}

LRESULT DdeConversation::on_message(UINT message, WPARAM wparam, LPARAM lparam) {
  if (message < WM_DDE_FIRST || message > WM_DDE_LAST) {
    return DefWindowProcA(handle(), message, wparam, lparam);
  }
  if (reinterpret_cast<HWND>(wparam) != client_) {
    return 0;
  }
  if (message == WM_DDE_TERMINATE) {
    if (!end_) {
      PostMessageA(client_, WM_DDE_TERMINATE, reinterpret_cast<WPARAM>(handle()), 0);
    }
    // The server deletes this object at its next look.
    topic_.reset();
    done_ = true;
  } else if (active_) {
    waiting_.push_back({message, lparam});
  } else if (topic_) {
    perform({message, lparam});
  }
  return 0;
}

/// Do a message of the program.
void DdeConversation::perform(const Message& message) {
  const auto unpack = [&message] {
    UINT_PTR low = 0, high = 0;
    UnpackDDElParam(message.message, message.parameter, &low, &high);
    FreeDDElParam(message.message, message.parameter);
    return std::pair(low, high);
  };
  switch (message.message) {
    case WM_DDE_REQUEST: request(LOWORD(message.parameter), HIWORD(message.parameter)); break;
    case WM_DDE_UNADVISE: {
      const ATOM item = HIWORD(message.parameter);
      answer(WM_DDE_UNADVISE, topic_->unadvise(name_of(item)), item);
      break;
    }
    case WM_DDE_EXECUTE: execute(reinterpret_cast<HGLOBAL>(message.parameter)); break;
    case WM_DDE_POKE: {
      const auto [data, item] = unpack();
      poke(reinterpret_cast<HGLOBAL>(data), static_cast<ATOM>(item));
      break;
    }
    case WM_DDE_ADVISE: {
      const auto [options, item] = unpack();
      advise(reinterpret_cast<HGLOBAL>(options), static_cast<ATOM>(item));
      break;
    }
    case WM_DDE_ACK: {
      const auto [status, item] = unpack();
      answered(static_cast<WORD>(status), static_cast<ATOM>(item));
      break;
    }
    default: break;
  }
}

void DdeConversation::request(UINT format, ATOM item) {
  const DdeAnswer reply = topic_->request(name_of(item), static_cast<int>(format));
  if (reply.code != kDdeOk) {
    answer(WM_DDE_REQUEST, reply.code, item);
    return;
  }
  // The program deletes the data and the atom.
  const HGLOBAL data = make_shared({kResponse | kRelease, static_cast<WORD>(format)}, reply.data);
  if (data == nullptr) {
    answer(WM_DDE_REQUEST, kDdeError, item);
  } else if (!post(WM_DDE_DATA, reinterpret_cast<UINT_PTR>(data), item)) {
    GlobalFree(data);
    GlobalDeleteAtom(item);
  }
}

void DdeConversation::poke(HGLOBAL data, ATOM item) {
  int code = kDdeError;
  bool releases = false;
  {
    const SharedMemory memory(data);
    ByteView content;
    if (const auto header = read_header(memory, content)) {
      releases = (header->flags & kRelease) != 0;
      code = topic_->poke(name_of(item), header->format, content);
    }
  }
  // If there is an error, the program keeps its data.
  if (releases && (code == kDdeOk || code == kDdeTruncated || code == kDdePending)) {
    GlobalFree(data);
  }
  active_ = {WM_DDE_POKE, static_cast<LPARAM>(item)};
  finish(code);
}

void DdeConversation::execute(HGLOBAL command) {
  std::string text;
  {
    const SharedMemory memory(command);
    const ByteView all = memory.view();
    text.assign(all.begin(), std::ranges::find(all, 0));
  }
  active_ = {WM_DDE_EXECUTE, reinterpret_cast<LPARAM>(command)};
  finish(topic_->execute(text));
}

/// Answer the command or the data that operates now, if it ended.
/// @param code  The code, or kDdePending.
void DdeConversation::finish(int code) {
  if (code == kDdePending) {
    return;
  }
  const Message message = *std::exchange(active_, std::nullopt);
  answer(message.message, code, static_cast<UINT_PTR>(message.parameter));
}

void DdeConversation::advise(HGLOBAL options, ATOM item) {
  int code = kDdeError;
  {
    const SharedMemory memory(options);
    ByteView rest;
    if (const auto header = read_header(memory, rest)) {
      code = topic_->advise(name_of(item), header->format, (header->flags & kDeferred) != 0, (header->flags & kAckRequest) != 0);
    }
  }
  if (code == kDdeOk) {
    GlobalFree(options);
  }
  answer(WM_DDE_ADVISE, code, item);
}

/// Learn that the program answered a notice.
void DdeConversation::answered(WORD status, ATOM item) {
  const std::string name = name_of(item);
  GlobalDeleteAtom(item);
  if (auto sent = sent_.extract(name); !sent.empty() && (status & kPositive) == 0) {
    GlobalFree(sent.mapped());  // The program did not use the data.
  }
  topic_->answered(name);
}

/// Send the answer to a message.
/// @param message  The message.
/// @param item     The atom of the item, or the command of the program.
void DdeConversation::answer(UINT message, int code, UINT_PTR item) {
  const WORD status = code == kDdeOk                                      ? kPositive
                      : code == kDdeTruncated && message == WM_DDE_POKE ? static_cast<WORD>(kPositive | kDdeTruncated)
                                                                          : static_cast<WORD>(code);
  if (!post(WM_DDE_ACK, status, item) && message != WM_DDE_EXECUTE) {
    GlobalDeleteAtom(static_cast<ATOM>(item));
  }
}

/// Send data to a program because of a link.
void DdeConversation::send(const DdeNotice& notice) {
  HGLOBAL data = nullptr;
  if (notice.data) {
    const WORD flags = kRelease | (notice.wants_answer ? kAckRequest : WORD{0});
    data = make_shared({flags, static_cast<WORD>(notice.format)}, *notice.data);
  }
  const ATOM item = GlobalAddAtomA(notice.item.c_str());
  if (!post(WM_DDE_DATA, reinterpret_cast<UINT_PTR>(data), item)) {
    GlobalDeleteAtom(item);
    if (data != nullptr) {
      GlobalFree(data);
    }
  } else if (notice.wants_answer && data != nullptr) {
    sent_[notice.item] = data;
  }
}

/// Send a message with two parameters to the program.
bool DdeConversation::post(UINT message, UINT_PTR low, UINT_PTR high) {
  const LPARAM parameter = PackDDElParam(message, low, high);
  if (PostMessageA(client_, message, reinterpret_cast<WPARAM>(handle()), parameter)) {
    return true;
  }
  FreeDDElParam(message, parameter);
  return false;
}

/// Tell the program that the conversation ends.
void DdeConversation::end() {
  topic_.reset();
  end_ = ApiTransport::Clock::now();
  PostMessageA(client_, WM_DDE_TERMINATE, reinterpret_cast<WPARAM>(handle()), 0);
}

void DdeConversation::poll() {
  constexpr auto kLongestEnd = 5s;
  if (!topic_) {
    // The program must also send a message about the end.
    done_ = done_ || (end_ && ApiTransport::Clock::now() - *end_ > kLongestEnd);
    return;
  }
  if (active_) {
    finish(topic_->finish().value_or(kDdePending));
  }
  while (!active_ && !waiting_.empty()) {
    const Message next = waiting_.front();
    waiting_.pop_front();
    perform(next);
  }
  // The program must get the last data before the end.
  for (const DdeNotice& notice : topic_->poll()) {
    send(notice);
  }
  if (topic_->ended()) {
    end();
  }
}

// ---------------------------------------------------------------------------
// The server

DdeServer::DdeServer(SessionService& service) : system_(std::make_unique<DdeServerSystem>(service)) {}
DdeServer::~DdeServer() = default;

LRESULT DdeServer::on_message(UINT message, WPARAM wparam, LPARAM lparam) {
  if (message == WM_DDE_INITIATE) {
    initiate(reinterpret_cast<HWND>(wparam), LOWORD(lparam), HIWORD(lparam));
    return 0;
  }
  if (message == WM_TIMER) {
    poll();
    return 0;
  }
  return DefWindowProcA(handle(), message, wparam, lparam);
}

/// Start the conversations that a program asked for.
/// @param client       The window of the program.
/// @param application  The name of the application, or 0 for each one.
/// @param topic        The name of the topic, or 0 for each one.
void DdeServer::initiate(HWND client, ATOM application, ATOM topic) {
  const std::string application_name = name_of(application), topic_name = name_of(topic);
  if (application != 0 && !is_dde_application(application_name)) {
    return;
  }
  if (topic != 0) {
    open(client, application != 0 ? application_name : dde_application(SessionType::Display3270, false), topic_name);
    return;
  }
  for (const std::string& name : dde_topics(ApiClient(system_->transport(), 0).sessions())) {
    open(client, application != 0 ? application_name : dde_application(SessionType::Display3270, false), name);
  }
}

/// Start one conversation.
void DdeServer::open(HWND client, const std::string& application, const std::string& topic) {
  const bool old = !application.ends_with("32");
  const auto menu_letter = dde_menu_session(topic);
  // A session and its menu are for one program at a time.
  const bool is_session = ascii::same(std::string_view(topic).substr(0, 7), "session");
  const std::string name = is_session || menu_letter ? topic : std::string();
  const bool is_used = !name.empty() && std::ranges::any_of(conversations_, [&](const auto& item) {
    return !item->done() && ascii::same(item->name(), name);
  });
  if (is_used) {
    return;
  }

  std::unique_ptr<DdeTopic> object;
  if (menu_letter) {
    const auto& sessions = app().sessions();
    const auto frame = std::ranges::find(sessions, *menu_letter, [](const SessionFrame* item) { return static_cast<char>(item->letter()); });
    if (frame != sessions.end() && (*frame)->describe().permitted) {
      object = make_dde_menu_topic(*system_, std::make_unique<ProgramMenu>(**frame), old);
    }
  } else {
    object = make_dde_topic(*system_, topic, old);
  }
  if (!object) {
    return;
  }
  auto conversation = std::make_unique<DdeConversation>(client, std::move(object), name);
  DdeConversation& started = *conversation;
  conversations_.push_back(std::move(conversation));
  SetTimer(handle(), kTimer, kTick, nullptr);
  started.start(application, topic);
}

/// Look for events of each conversation, and delete the ones that ended.
void DdeServer::poll() {
  // A conversation can start while a different one looks.
  for (std::size_t i = 0; i < conversations_.size(); ++i) {
    conversations_[i]->poll();
  }
  std::erase_if(conversations_, [](const auto& item) { return item->done(); });
  if (conversations_.empty()) {
    KillTimer(handle(), kTimer);
  }
}

}  // namespace openpcomm

#endif
