// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/host_access.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

#include "openpcomm/ascii.h"
#include "openpcomm/macro.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

/// Return a sentence for the user.
const char* text_of(ApiResult result) {
  switch (result) {
    case ApiResult::NoEmulator: return "OpenPCOMM does not operate.";
    case ApiResult::NoSession: return "There is no such session, or the user does not permit programs to use it.";
    case ApiResult::Closed: return "The session stopped.";
    case ApiResult::Busy: return "The host or a file transfer uses the session.";
    case ApiResult::Locked: return "The keyboard is locked, or the place is not in an input field.";
    case ApiResult::BadPosition: return "The place is not on the screen.";
    case ApiResult::BadParameter: return "A parameter is not correct.";
    case ApiResult::InUse: return "A different program uses this.";
    case ApiResult::NotFound: return "There is no such file.";
    case ApiResult::NotSupported: return "This session does not have the function.";
    default: return "The function did not operate.";
  }
}

/// Return an ASCII letter in lower case.
char32_t lower(char32_t c) { return c < 0x80 ? static_cast<char32_t>(ascii::lower(static_cast<char>(c))) : c; }
/// Return a compare function for characters.
auto comparer(bool any_case) {
  return [any_case](char32_t a, char32_t b) { return a == b || (any_case && lower(a) == lower(b)); };
}

char32_t character_of(const ApiCell& cell) { return cell.character == 0 ? U' ' : cell.character; }

}  // namespace

HostAccessError::HostAccessError(ApiResult result) : std::runtime_error(text_of(result)), result_(result) {}

// ---------------------------------------------------------------------------
// The codes of the planes

/// Return a color of the 3270 as a color of a PC.
/// @param bright  True for the bright form.
static std::uint8_t pc_color(std::uint8_t color, bool bright) {
  // The colors from 0 to 15: neutral, blue, red, pink, green, turquoise,
  // yellow, white, black, deep blue, orange, purple, pale green, pale
  // turquoise, grey and bright white.
  static constexpr std::array<std::uint8_t, 16> kColors = {7, 9, 12, 13, 10, 11, 14, 15, 0, 1, 6, 5, 2, 3, 8, 15};
  const std::uint8_t out = kColors[color & 15];
  return bright && out != 0 ? out | 8 : out;
}

std::uint8_t color_code(const ApiCell& cell) {
  std::uint8_t text = pc_color(cell.foreground, cell.is(ApiCell::kBright));
  std::uint8_t back = cell.background == 0 ? 0 : pc_color(cell.background, false);
  if (cell.is(ApiCell::kReverse)) {
    std::swap(text, back);
  }
  return static_cast<std::uint8_t>((back & 7) << 4 | text);
}

std::uint8_t extended_code(const ApiView& view, const ApiCell& cell) {
  const auto bit = [&cell](std::uint8_t look, int value) { return cell.is(look) ? value : 0; };
  switch (view.keyboard) {
    case KeyboardType::Keyboard5250:
      return static_cast<std::uint8_t>(bit(ApiCell::kReverse, 0x80) | bit(ApiCell::kUnderline, 0x40) |
                                       bit(ApiCell::kBlink, 0x20) | bit(ApiCell::kSeparator, 0x10));
    case KeyboardType::KeyboardVt:
      return static_cast<std::uint8_t>(bit(ApiCell::kBright, 0x08) | bit(ApiCell::kUnderline, 0x04) |
                                       bit(ApiCell::kBlink, 0x02) | bit(ApiCell::kReverse, 0x01));
    default: break;
  }
  const int highlight = cell.is(ApiCell::kUnderline) ? 0xc0 : cell.is(ApiCell::kReverse) ? 0x80 : bit(ApiCell::kBlink, 0x40);
  const int color = cell.has_color && cell.foreground < 8 ? cell.foreground << 3 : 0;
  return static_cast<std::uint8_t>(highlight | color);
}

bool has_code(const ApiView& view, int position, std::uint8_t wanted, std::uint8_t mask, HostPlane plane) {
  if (position < 0 || position >= view.size()) {
    return false;
  }
  const ApiCell& cell = view.cells[static_cast<std::size_t>(position)];
  const auto same = [&](char32_t code) { return ((code ^ wanted) & mask) == 0; };
  const auto in = [&](HostPlane one) { return plane == one || plane == HostPlane::All; };
  return (in(HostPlane::Text) && character_of(cell) < 0x100 && same(character_of(cell))) ||
         (in(HostPlane::Color) && same(color_code(cell))) || (in(HostPlane::Field) && same(cell.attribute)) ||
         (in(HostPlane::ExtendedField) && same(extended_code(view, cell)));
}

// ---------------------------------------------------------------------------
// The text

std::optional<int> position_of(const ApiView& view, int row, int column) {
  row += row < 0 ? view.rows() + 1 : 0;
  column += column < 0 ? view.columns() + 1 : 0;
  const bool good = row >= 1 && row <= view.rows() && column >= 1 && column <= view.columns();
  return good ? std::optional((row - 1) * view.columns() + column - 1) : std::nullopt;
}

std::u32string text_of(const ApiView& view, int start, int length) {
  std::u32string out;
  for (int i = std::max(start, 0); i < view.size() && i - start < length; ++i) {
    out += character_of(view.cells[static_cast<std::size_t>(i)]);
  }
  return out;
}

std::u32string text_of(const ApiView& view, const HostArea& area) {
  std::u32string out;
  const int left = std::max(area.left, 0);
  for (int row = std::max(area.top, 0); row <= std::min(area.bottom, view.rows() - 1); ++row) {
    out += text_of(view, row * view.columns() + left, std::min(area.right, view.columns() - 1) - left + 1);
  }
  return out;
}

bool contains(std::u32string_view text, std::u32string_view wanted, bool any_case) {
  return !std::ranges::search(text, wanted, comparer(any_case)).empty() || wanted.empty();
}

std::optional<int> find_text(const ApiView& view, std::u32string_view wanted, int start, bool back, bool any_case) {
  const std::u32string all = text_of(view);
  const int last = view.size() - static_cast<int>(wanted.size());
  const auto is_at = [&](int place) { return std::equal(wanted.begin(), wanted.end(), all.begin() + place, comparer(any_case)); };
  for (int place = back ? std::min(start, last) : std::max(start, 0); place >= 0 && place <= last; place += back ? -1 : 1) {
    if (is_at(place)) {
      return place;
    }
  }
  return std::nullopt;
}

bool has_text_at(const ApiView& view, std::u32string_view wanted, int position, bool any_case) {
  return position >= 0 &&
         std::ranges::equal(text_of(view, position, static_cast<int>(wanted.size())), wanted, comparer(any_case));
}

std::optional<int> find_field(const ApiView& view, std::string_view which, int position) {
  const auto sign = [&](std::size_t at) { return at < which.size() && which[at] != '\0' ? which[at] : ' '; };
  const char direction = sign(0), type = sign(1);
  const int start = view.field_at(position);
  if (start < 0 || std::string_view(" TNP").find(direction) == std::string_view::npos) {
    return std::nullopt;
  }
  if (direction != 'N' && direction != 'P') {
    return start;
  }
  const int count = static_cast<int>(view.fields.size());
  const int step = direction == 'N' ? 1 : count - 1;
  for (int i = 1; i < count; ++i) {
    const int index = (start + i * step) % count;
    if ((type != 'P' && type != 'U') || view.fields[static_cast<std::size_t>(index)].is_protected == (type == 'P')) {
      return index;
    }
  }
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// The state of the session

HostInhibit inhibit_of(const OperatorInfo& info) {
  switch (info.inhibit) {
    case Inhibit::None: return HostInhibit::None;
    case Inhibit::Wait:
    case Inhibit::System: return HostInhibit::SystemWait;
    case Inhibit::NotConnected: return HostInhibit::CommunicationCheck;
    default: return HostInhibit::Other;
  }
}

bool is_numeric(const ApiView& view) {
  const int field = view.field_at(view.cursor);
  return field >= 0 && view.fields[static_cast<std::size_t>(field)].numeric;
}

bool is_application_ready(const ApiView& view) {
  return view.info.inhibit != Inhibit::NotConnected &&
         std::ranges::any_of(view.cells, [](const ApiCell& cell) { return character_of(cell) != U' '; });
}

const char* connection_type(SessionType type) {
  switch (type) {
    case SessionType::Display5250: return "DISP5250";
    case SessionType::DisplayVt: return "ASCII";
    case SessionType::Printer3270: return "PRNT3270";
    case SessionType::Printer5250: return "PRNT5250";
    default: return "DISP3270";
  }
}

// ---------------------------------------------------------------------------
// ScreenDescription

void ScreenDescription::add_attribute(std::uint8_t code, int row, int column, HostPlane plane) {
  attributes_.push_back({code, row, column, plane});
}
void ScreenDescription::set_cursor(int row, int column) { cursor_ = {row, column}; }
void ScreenDescription::add_text(std::u32string text, int row, int column, bool any_case) {
  texts_.push_back({std::move(text), {row, column, 0, 0}, any_case});
}
void ScreenDescription::add_text(std::u32string text, const HostArea& area, bool any_case) {
  texts_.push_back({std::move(text), area, any_case});
}

bool ScreenDescription::matches(const ApiView& view) const {
  const auto inputs = [&view] { return std::ranges::count(view.fields, false, &ApiField::is_protected); };
  if ((ready_ && view.info.inhibit != Inhibit::None) ||
      (cursor_ && view.cursor != position_of(view, cursor_->first, cursor_->second)) ||
      (fields_ && *fields_ != static_cast<int>(view.fields.size())) || (inputs_ && *inputs_ != inputs())) {
    return false;
  }
  const auto has_attribute = [&view](const Attribute& item) {
    return has_code(view, position_of(view, item.row, item.column).value_or(-1), item.code, 0xff, item.plane);
  };
  const auto has_text = [&view](const Text& item) {
    const HostArea& area = item.area;
    if (area.bottom != 0) {
      return contains(text_of(view, HostArea{area.top - 1, area.left - 1, area.bottom - 1, area.right - 1}), item.text,
                      item.any_case);
    }
    return area.top == 0 ? contains(text_of(view), item.text, item.any_case)
                         : has_text_at(view, item.text, position_of(view, area.top, area.left).value_or(-1), item.any_case);
  };
  return std::ranges::all_of(attributes_, has_attribute) && std::ranges::all_of(texts_, has_text);
}

// ---------------------------------------------------------------------------
// HostLink

/// Give an error if a result is not good.
void HostLink::check(ApiResult result) const {
  if (result != ApiResult::Ok) {
    throw HostAccessError(result);
  }
}

/// Do a request for the session.
ApiReply HostLink::request(ApiOperation operation, int first, const std::string& text) {
  if (letter_ == 0) {
    throw HostAccessError(ApiResult::NoSession, "Select a session first.");
  }
  ApiReply reply = client_.send(operation, letter_, first, 0, 0, text);
  check(reply.result);
  return reply;
}

void HostLink::select(char letter) {
  if (letter_ != 0 && letter != letter_) {
    throw HostAccessError(ApiResult::BadParameter, "This object has a session already.");
  }
  ApiResult result = ApiResult::Ok;
  client_.describe(letter, &result);
  check(result);
  letter_ = letter;
}

ApiSession HostLink::session() {
  if (letter_ == 0) {
    throw HostAccessError(ApiResult::NoSession, "Select a session first.");
  }
  ApiSession none;
  none.permitted = false;
  none.letter = letter_;
  return client_.describe(letter_).value_or(none);
}

ApiView HostLink::view() { return from_bytes<ApiView>(request(ApiOperation::Look).data).value_or(ApiView{}); }
void HostLink::connect(bool connect) { request(ApiOperation::Connect, connect ? 1 : 0); }
void HostLink::point(int position) { request(ApiOperation::Point, position); }
void HostLink::write(const std::string& text, int position) { request(ApiOperation::Write, position, text); }

void HostLink::fill(std::u32string_view text, int position, int length) {
  const int cursor = view().cursor;
  point(position);
  check(client_.press(letter_, {api_key(Key::EraseEndOfField)}).result);
  point(cursor);
  std::string out;
  for (const char32_t character : text.substr(0, static_cast<std::size_t>(length))) {
    append_utf8(out, character);
  }
  write(out, position);
}

void HostLink::send_keys(const std::string& text) {
  const Macro keys = Macro::from_keys(text);
  if (!keys.error().empty()) {
    throw HostAccessError(ApiResult::BadParameter, keys.error());
  }
  std::vector<std::uint32_t> codes;
  for (const MacroStep& step : keys.steps()) {
    const Action& action = std::get<Action>(step.what);
    if (const auto* typed = std::get_if<TypeText>(&action)) {
      for (std::string_view rest = typed->text; !rest.empty();) {
        codes.push_back(take_utf8(rest));
      }
    } else if (const auto* key = std::get_if<Key>(&action)) {
      codes.push_back(api_key(*key));
    } else if (action == Action(Command::PrintScreen)) {
      codes.push_back(api_command(ApiCommand::PrintScreen));
    } else {
      throw HostAccessError(ApiResult::NotSupported, "A program cannot use the key " + action_text(action) + ".");
    }
  }
  request(ApiOperation::Describe);  // Examine the session.
  constexpr std::chrono::minutes kLongest{1};
  check(client_.press_all(letter_, std::move(codes), kLongest).result);
}

void HostLink::play(const std::string& name) {
  request(ApiOperation::Play, 0, name);
  // The macro starts after the answer.
  constexpr std::chrono::milliseconds kStart{500};
  client_.wait(kStart, [this] { return session().playing; });
  client_.wait(std::nullopt, [this] { return !session().playing; });
}

bool HostLink::wait(const Condition& condition, Time limit, bool ready) {
  const unsigned cancels = cancels_;
  bool found = false, canceled = false;
  const bool good = client_.wait(limit, [&] {
    canceled = cancels_ != cancels;
    const ApiView now = view();
    found = found || condition(now);
    return canceled || (found && (!ready || now.info.inhibit == Inhibit::None));
  });
  return good && !canceled;
}

void HostLink::pause(std::chrono::milliseconds time) {
  const unsigned cancels = cancels_;
  client_.wait(time, [&] { return cancels_ != cancels; });
}

ApiWindow HostLink::window() {
  return from_bytes<ApiWindow>(request(ApiOperation::GetWindow).data).value_or(ApiWindow{});
}
void HostLink::set_window(const ApiWindow& window) {
  request(ApiOperation::Describe);
  check(client_.set_window(letter_, window));
}
void HostLink::rename(const std::string& title) { request(ApiOperation::Rename, static_cast<int>(ApiName::Window), title); }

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

int transfer_code(const ApiProgress& progress) {
  constexpr int kComplete = 3, kNoFile = 5, kError = 9, kStopped = 12, kCanceled = 27;
  // The number in the message of the host is the code.
  const int host_code = code_of_message(progress.message);
  switch (progress.state) {
    case ApiProgress::State::Complete: return host_code != 0 ? host_code : kComplete;
    case ApiProgress::State::Failed: return host_code > kComplete ? host_code : kError;
    case ApiProgress::State::NoFile: return kNoFile;
    case ApiProgress::State::Cancelled: return kCanceled;
    case ApiProgress::State::None: return kStopped;
    default: return kError;
  }
}

std::string transfer_command(const std::string& local, const std::string& host, const std::string& options) {
  const std::size_t first = std::min(options.find_first_not_of(" ("), options.size());
  return "\"" + local + "\" " + host + " ( " + options.substr(first);
}

int HostLink::transfer(bool send, const std::string& local, const std::string& host, const std::string& options) {
  request(ApiOperation::Transfer, send ? 1 : 0, transfer_command(local, host, options));
  ApiProgress progress;
  client_.wait(std::nullopt, [&] {
    progress = client_.progress(letter_);
    return progress.state != ApiProgress::State::Running;
  });
  return transfer_code(progress);
}

// ---------------------------------------------------------------------------
// HostWatch

HostWatch::HostWatch(ApiTransport& transport, std::uint64_t client, char letter, ApiWatch watch, int changes)
    : client_(transport, client), letter_(letter), watch_(watch) {
  if (const ApiResult result = client_.watch(letter, watch, changes, true, {}); result != ApiResult::Ok) {
    throw HostAccessError(result);
  }
}

HostWatch::~HostWatch() {
  if (!ended_) {
    client_.send(ApiOperation::Unwatch, letter_, static_cast<int>(watch_));
  }
}

std::optional<HostWatch::Event> HostWatch::next() {
  const bool keys = watch_ == ApiWatch::Keys;
  const ApiReply reply = keys ? client_.send(ApiOperation::NextKey, letter_)
                              : client_.send(ApiOperation::Events, letter_, static_cast<int>(watch_));
  ended_ = reply.result != ApiResult::Ok && reply.result != ApiResult::Empty;
  if (reply.result != ApiResult::Ok || (!keys && reply.number == 0)) {
    return std::nullopt;
  }
  return keys ? Event{0, static_cast<std::uint32_t>(reply.number)} : Event{reply.number, 0};
}

void HostWatch::pass(const Event& event) { client_.press(letter_, {event.key}); }

std::string host_key_name(std::uint32_t code) {
  if ((code & kApiKey) != 0) {
    return short_key_name(static_cast<Key>(code & 0xff));
  }
  std::string out;
  append_utf8(out, static_cast<char32_t>(code));
  return out;
}

// ---------------------------------------------------------------------------
// The sessions

namespace {

/// Return the value of a parameter, or no value. The case of the name has no
/// effect, and single quotation marks keep a value together.
std::optional<std::string> parameter(std::string_view text, std::string_view name) {
  while (!text.empty()) {
    text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
    const std::size_t equals = text.find('=');
    if (equals == std::string_view::npos) {
      break;
    }
    const std::string_view word = text.substr(0, text.find_last_not_of(' ', equals - 1) + 1).substr(0, equals);
    text.remove_prefix(equals + 1);
    text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
    const bool quoted = text.starts_with('\'');
    text.remove_prefix(quoted ? 1 : 0);
    const std::size_t end = std::min(text.find(quoted ? '\'' : ' '), text.size());
    if (ascii::same(word, name)) {
      return std::string(text.substr(0, end));
    }
    text.remove_prefix(std::min(end + (quoted ? 1 : 0), text.size()));
  }
  return std::nullopt;
}

/// Return the number of a value in a list.
/// @return The index, or -1 if the list does not have it.
int choice(const std::string& value, std::initializer_list<std::string_view> list) {
  const auto found = std::ranges::find_if(list, [&](std::string_view item) { return ascii::same(value, item); });
  return found == list.end() ? -1 : static_cast<int>(found - list.begin());
}

}  // namespace

char start_session(ApiClient& client, const std::string& parameters) {
  const auto profile = parameter(parameters, "PROFILE");
  const std::string name = parameter(parameters, "CONNNAME").value_or("");
  const int show = choice(parameter(parameters, "WINSTATE").value_or("RESTORE"), {"RESTORE", "HIDE", "MIN", "MAX"});
  if (!profile || profile->empty() || name.size() > 1 || show < 0) {
    throw HostAccessError(ApiResult::BadParameter);
  }
  const char letter = name.empty() ? '\0' : name[0] >= 'a' && name[0] <= 'z' ? static_cast<char>(name[0] - 32) : name[0];
  const ApiReply reply = client.send(ApiOperation::Start, letter, show, 0, 0, *profile);
  if (reply.result != ApiResult::Ok) {
    throw HostAccessError(reply.result);
  }
  return static_cast<char>(reply.number);
}

void stop_session(ApiClient& client, char letter, const std::string& parameters) {
  const int save = choice(parameter(parameters, "SAVEPROFILE").value_or("DEFAULT"), {"DEFAULT", "YES", "NO"});
  if (save < 0) {
    throw HostAccessError(ApiResult::BadParameter);
  }
  if (const ApiResult result = client.send(ApiOperation::Stop, letter, save).result; result != ApiResult::Ok) {
    throw HostAccessError(result);
  }
  constexpr std::chrono::seconds kLongest{10};
  client.wait(kLongest, [&] { return !client.describe(letter); });
}

}  // namespace openpcomm
