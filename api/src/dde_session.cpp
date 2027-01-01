// SPDX-License-Identifier: AGPL-3.0-only
// The DDE conversations about the emulator, about a session and for
// structured fields.
#include <cstdio>
#include <functional>
#include <span>

#include "dde_data.h"
#include "openpcomm/ascii.h"
#include "openpcomm/dde_topic.h"
#include "openpcomm/host_access.h"
#include "openpcomm/macro.h"
#include "openpcomm/mnemonics.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

using namespace std::chrono_literals;

/// Return the state of a window.
std::string window_state(const std::optional<ApiWindow>& window) {
  const auto has = [&](int flag) { return window && (window->flags & flag) != 0; };
  return has(ApiWindow::kInvisible)    ? "Invisible"
         : has(ApiWindow::kMinimized) ? "Minimized"
         : has(ApiWindow::kMaximized) ? "Maximized"
                                       : "Normal";
}

/// Return the character of a cell for a program. An attribute, an empty
/// position and a character that does not show are blanks.
char byte_of(const ApiCell& cell, const PcCodePage& page) {
  if (cell.character < 0x20 || cell.is(ApiCell::kHidden)) {
    return ' ';
  }
  Bytes out;
  page.append(out, cell.character);
  return static_cast<char>(out.front());
}

/// Return text in the code page of Windows as UTF-8.
std::string utf8_of(std::string_view text, const PcCodePage& page) {
  std::string out;
  for (const char c : text) {
    append_utf8(out, page.to_unicode(static_cast<std::uint8_t>(c)));
  }
  return out;
}

/// Return the information area as the 80 characters that the manual shows.
std::string area_text(const ApiView& view) {
  std::string out(80, ' ');
  const auto put = [&out](std::size_t place, std::string_view text) { out.replace(place, text.size(), text); };
  constexpr std::size_t kInhibit = 9, kCommunication = 19, kMessage = 25, kNumeric = 42, kCaps = 43, kInsert = 52;
  using Owner = OperatorInfo::Owner;
  const Owner owner = view.info.owner;
  if (view.info.inhibit != Inhibit::NotConnected) {
    put(0, owner == Owner::Application || owner == Owner::Text ? "LU-LU" : owner == Owner::ControlPoint ? "SSCP-LU" : "ONLINE");
  }
  switch (view.info.inhibit) {
    case Inhibit::None: break;
    case Inhibit::NotConnected:
      put(kInhibit, "X CCHK");
      put(kCommunication, "COMM");
      break;
    case Inhibit::Wait: put(kInhibit, "X TWAIT"); break;
    case Inhibit::System: put(kInhibit, "X SYSTEM"); break;
    case Inhibit::ProtectedField: put(kInhibit, "X WRONG"); break;
    case Inhibit::FieldFull: put(kInhibit, "X MUCH"); break;
    case Inhibit::WrongSet:
    case Inhibit::NotSupported: put(kInhibit, "X -f"); break;
    case Inhibit::OperatorError: put(kInhibit, "X II"); break;
    default: put(kInhibit, "X"); break;
  }
  if (view.info.message_waiting) {
    put(kMessage, "MW");
  }
  constexpr int kCapsLock = 1;
  if (is_numeric(view)) {
    put(kNumeric, "NUM");
  } else if ((view.session.key_locks & kCapsLock) != 0) {
    put(kCaps, "A");
  }
  if (view.info.insert) {
    put(kInsert, "^");
  }
  return out;
}

// ---------------------------------------------------------------------------
// The conversation about the emulator

class SystemTopic final : public DdeTopic {
 public:
  explicit SystemTopic(DdeSystem& system) : DdeTopic(system), client_(system.transport(), system.new_client()) {}

 protected:
  DdeAnswer get(const DdeItem& item, int format) override {
    if (format != kDdeText) {
      return {kDdeBadFormat};
    }
    DdeWriter out;
    if (item.name == "SYSITEMS") {
      out.text("SysItems\tTopics\tStatus\tFormats\tSysCon");
    } else if (item.name == "TOPICS") {
      std::string list;
      for (const std::string& topic : dde_topics(client_.sessions())) {
        list += (list.empty() ? "" : "\t") + topic;
      }
      out.text(list);
    } else if (item.name == "FORMATS") {
      out.text("CF_TEXT\tCF_DSPTEXT");
    } else if (item.name == "SYSCON") {
      // The version and the release of the interface in the public manual.
      out.raw("5\t50\t\t\tVGA\t").digits(host_page()).byte(0);
    } else if (item.name == "STATUS") {
      for (const ApiSession& session : client_.sessions()) {
        const bool is_5250 = session.type == SessionType::Display5250 || session.type == SessionType::Printer5250;
        const bool is_vt = session.type == SessionType::DisplayVt;
        out.byte(session.letter).raw(is_5250 ? "\t400\t5250\t" : is_vt ? "\tASCII\tVT\t" : "\t370\t3270\t");
        out.raw(window_state(client_.window(session.letter))).raw("\r\n");
      }
      out.byte(0);
    } else {
      return {kDdeError};
    }
    return {kDdeOk, out.take()};
  }

  int set(const DdeItem& item, int, ByteView data) override {
    return item.name == "CONV" ? convert_for_dde(system(), data, host_page()) : kDdeError;
  }

 private:
  /// Return the code page of the first session.
  int host_page() {
    const auto sessions = client_.sessions();
    return sessions.empty() ? ApiSession{}.code_page : sessions.front().code_page;
  }

  ApiClient client_;
};

// ---------------------------------------------------------------------------
// The conversation about a session

class SessionTopic final : public DdeTopic {
 public:
  /// @param links_only  True if the program can only start links.
  SessionTopic(DdeSystem& system, char letter, bool old, bool links_only)
      : DdeTopic(system), client_(system.transport(), system.new_client()), letter_(letter), old_(old), links_only_(links_only) {}
  ~SessionTopic() override {
    unadvise({});
    client_.send(ApiOperation::Hold, letter_, 0);
  }

  int execute(const std::string& command) override;
  std::optional<int> finish() override {
    const auto code = work_ ? work_() : std::optional<int>(kDdeOk);
    if (code) {
      work_ = nullptr;
    }
    return code;
  }
  bool ended() override { return !client_.describe(letter_); }

 protected:
  DdeAnswer get(const DdeItem& item, int format) override;
  int set(const DdeItem& item, int format, ByteView data) override;
  int start(Link& link) override;
  void stop(const Link& link) override;
  void look() override;
  std::optional<Bytes> next(Link& link) override;

 private:
  /// The condition for EPS, FIELD and STRING.
  struct Condition {
    int start = 0, length = 0;
    bool back = false, field_only = false;
    std::string text = {};
  };
  /// The text that a link for PS waits for.
  struct Target {
    int start = 0;
    bool any_case = false;
    std::string text = {};
  };

  static Link* link_of(std::vector<Link>& links, std::string_view name) {
    const auto found = std::ranges::find_if(links, [&](const Link& link) { return link.item.name == name; });
    return found == links.end() ? nullptr : &*found;
  }
  /// Return the watch for a link, or no value if it needs none.
  static std::optional<ApiWatch> watch_of(const Link& link) {
    const std::string& name = link.item.name;
    return name == "CLOSE"                 ? std::optional(ApiWatch::Closing)
           : name == "KEYS"                ? std::optional(ApiWatch::Keys)
           : name == "MOUSE"               ? std::optional(ApiWatch::Clicks)
           : name == "PS" || name == "OIA" ? std::optional(ApiWatch::Update)
                                           : std::nullopt;
  }

  const PcCodePage& page() { return system().code_page(); }
  std::string text_of_screen(const ApiView& view) {
    std::string out;
    for (const ApiCell& cell : view.cells) {
      out += byte_of(cell, page());
    }
    return out;
  }
  Bytes screen(const ApiView& view, int start, int length, int format, bool part);
  DdeAnswer part_of_screen(const ApiView& view, const Condition& condition, int format);
  DdeAnswer find(const ApiView& view, const Condition& condition, int format);
  DdeAnswer field(const ApiView& view, const DdeItem& item, int format);
  DdeAnswer status(const ApiView& view);
  DdeAnswer rectangle(const ApiView& view, const DdeItem& item);
  Bytes key_data(std::uint32_t code, int format);
  Bytes click_data(std::uint32_t code, int format);
  std::optional<Target> target_of(const DdeItem& item) const;

  int set_condition(ByteView data);
  int set_target(ByteView data);
  int set_cursor(int format, ByteView data);
  int set_clicks(int format, ByteView data);
  int write(const DdeItem& item, int format, ByteView data);
  int press(ByteView data);

  int start_work(std::function<std::optional<int>()> work) {
    work_ = std::move(work);
    return finish().value_or(kDdePending);
  }
  int play(const std::string& macro);
  int send_keys(const DdeItem& item);
  int change_window(const DdeItem& item);
  int transfer(const DdeItem& item);

  ApiClient client_;
  char letter_;
  bool old_;
  bool links_only_;
  std::function<std::optional<int>()> work_;
  std::optional<Condition> condition_;
  std::optional<Target> target_;
  int clicks_ = kLeftClick | kRightClick | kMiddleClick | kSingleClick | kDoubleClick;
  bool click_text_ = true;
  int new_closes_ = 0, closes_ = 0;     ///< The requests to close, before and after the program learned about them.
  std::optional<std::uint32_t> key_, click_;  ///< The last ones that the program learned about.
};

/// Return a part of a screen and its fields.
/// @param start   The first position.
/// @param length  The number of positions. They can continue at the start of
///                the screen.
/// @param part    False for the data of the item PS.
Bytes SessionTopic::screen(const ApiView& view, int start, int length, int format, bool part) {
  const bool structure = format == kDdeStructure;
  std::string text;
  int rows = 1;
  for (int i = 0; i < length; ++i) {
    const int position = (start + i) % view.size();
    text += byte_of(view.cells[static_cast<std::size_t>(position)], page());
    if (!structure && (position + 1) % view.columns() == 0 && i + 1 < length) {
      text += "\r\n";
      ++rows;
    }
  }
  std::vector<ApiField> fields;
  std::ranges::copy_if(view.fields, std::back_inserter(fields), [&](const ApiField& field) {
    const int end = field.start + field.length, size = view.size();
    const auto overlaps = [&](int shift) { return field.start < start + length + shift && end > start + shift; };
    return !part || overlaps(0) || overlaps(size) || overlaps(-size);
  });

  DdeWriter out;
  const int count = static_cast<int>(fields.size());
  if (structure) {
    (part ? out.word(start).word(length) : out.word(length)).word(view.rows()).word(view.columns());
    // The fields come after the text and its null.
    out.word(0).word(count).word(length + 1).text(text);
    for (const ApiField& field : fields) {
      old_ ? out.byte(field.attribute).byte(0).word(field.start).word(field.length)
           : out.word(field.start).word(field.length).byte(field.attribute).byte(0);
    }
    return out.take();
  }
  (part ? out.digits(start).tab().digits(length) : out.digits(length)).tab();
  out.digits(part ? rows : view.rows()).tab().digits(view.columns()).tab().text(text);
  out.tab().digits(count).tab();
  for (const ApiField& field : fields) {
    out.digits(field.start).tab().digits(field.length).tab().byte(field.attribute).tab();
  }
  out.byte(0);
  return out.take();
}

DdeAnswer SessionTopic::part_of_screen(const ApiView& view, const Condition& condition, int format) {
  constexpr int kBadCondition = 1;
  int start = condition.start, length = condition.length;
  if (start < 0 || start >= view.size()) {
    return {kBadCondition};
  }
  if (condition.field_only) {
    const int index = view.field_at(start);
    if (index >= 0) {
      start = view.fields[static_cast<std::size_t>(index)].start;
      length = view.fields[static_cast<std::size_t>(index)].length;
    } else {
      length = view.size() - start;
    }
  } else if (length < 1 || start + length > view.size()) {
    return {kBadCondition};
  }
  return {kDdeOk, screen(view, start, length, format, true)};
}

/// Find a text on the screen.
DdeAnswer SessionTopic::find(const ApiView& view, const Condition& condition, int format) {
  constexpr int kBadPosition = 1, kNotFound = 2;
  constexpr std::size_t kLongest = 255;
  const std::string& wanted = condition.text;
  if (condition.start < 0 || condition.start >= view.size() || wanted.empty() || wanted.size() > kLongest) {
    return {kBadPosition};
  }
  int first = condition.start, length = condition.length;
  if (const int index = condition.field_only ? view.field_at(first) : -1; index >= 0) {
    first = view.fields[static_cast<std::size_t>(index)].start;
    length = view.fields[static_cast<std::size_t>(index)].length;
  } else if (condition.back) {
    // The search goes to the start of the screen.
    length = std::min(length, first + 1);
    first -= length - 1;
  }
  const std::string area = (text_of_screen(view) + text_of_screen(view)).substr(static_cast<std::size_t>(first), static_cast<std::size_t>(length));
  const std::size_t found = condition.back ? area.rfind(wanted) : area.find(wanted);
  const int place = (first + static_cast<int>(found)) % view.size();
  DdeWriter out;
  if (found == std::string::npos) {
    return format == kDdeStructure ? DdeAnswer{kNotFound} : DdeAnswer{kDdeOk, out.text("None").take()};
  }
  return {kDdeOk, format == kDdeStructure ? out.word(place).take() : out.digits(place).byte(0).take()};
}

/// Return the data about a field.
DdeAnswer SessionTopic::field(const ApiView& view, const DdeItem& item, int format) {
  constexpr int kBadPosition = 1, kNoFields = 2;
  const auto position = item.parameters.empty() && condition_ ? std::optional(condition_->start) : item.number(0);
  if (!position || *position < 0 || *position >= view.size()) {
    return {kBadPosition};
  }
  DdeWriter out;
  if (view.fields.empty()) {
    return format == kDdeStructure ? DdeAnswer{kNoFields} : DdeAnswer{kDdeOk, out.text("Unformatted").take()};
  }
  const auto index = find_field(view, item.text(1), *position);
  if (!index) {
    return {kBadPosition};
  }
  const ApiField& found = view.fields[static_cast<std::size_t>(*index)];
  if (format == kDdeStructure) {
    return {kDdeOk, old_ ? out.byte(found.attribute).byte(0).word(found.start).word(found.length).take()
                         : out.word(found.start).word(found.length).byte(found.attribute).byte(0).take()};
  }
  // Each group of bits of the attribute is a number: its first bit from the
  // right, and its size.
  using Bits = std::pair<int, int>;
  static constexpr Bits k3270[] = {{5, 1}, {4, 1}, {2, 2}, {0, 1}};
  static constexpr Bits k5250[] = {{7, 1}, {6, 1}, {5, 1}, {4, 1}, {1, 3}, {0, 1}};
  const bool is_5250 = view.keyboard == KeyboardType::Keyboard5250;
  out.raw("Formatted\t");
  for (const auto& [shift, size] : is_5250 ? std::span<const Bits>(k5250) : std::span<const Bits>(k3270)) {
    out.byte('0' + (found.attribute >> shift & ((1 << size) - 1))).tab();
  }
  return {kDdeOk, out.digits(found.start).tab().digits(found.length).byte(0).take()};
}

/// Return the data about the session and its window.
DdeAnswer SessionTopic::status(const ApiView& view) {
  const auto window = client_.window(letter_);
  const Block& mark = view.mark;
  const bool marked = mark.rows > 0;
  constexpr int kBusy = 4, kLocked = 5;
  const Inhibit inhibit = view.info.inhibit;
  const int state = inhibit == Inhibit::None                                  ? 0
                    : inhibit == Inhibit::Wait || inhibit == Inhibit::System ? kBusy
                                                                              : kLocked;
  std::string out = window_state(window) + "\tDDE";
  for (const int number : {view.columns(), view.rows(), view.cursor % view.columns(), view.cursor / view.columns()}) {
    out += "\t" + std::to_string(number);
  }
  out += marked ? "\tSized" : "\tClosed";
  for (const int number : {mark.column, mark.row, marked ? mark.column + mark.columns - 1 : 0,
                           marked ? mark.row + mark.rows - 1 : 0, state}) {
    out += "\t" + std::to_string(number);
  }
  char handle[24];
  std::snprintf(handle, sizeof handle, "\t%04llX", static_cast<unsigned long long>(view.session.window));
  return {kDdeOk, DdeWriter().text(out + handle).take()};
}

/// Return the text of a rectangle: the one in the item, or the one that the
/// user marked.
DdeAnswer SessionTopic::rectangle(const ApiView& view, const DdeItem& item) {
  Block block = view.mark;
  const std::size_t count = item.parameters.size();
  if (count == 2 || count == 4) {
    std::vector<int> numbers;
    for (std::size_t i = 0; i < count; ++i) {
      const auto number = item.number(i);
      if (!number || *number < 0 || *number >= view.size()) {
        return {kDdeError};
      }
      numbers.push_back(*number);
    }
    if (count == 2) {
      const int columns = view.columns();
      numbers = {numbers[0] / columns, numbers[0] % columns, numbers[1] / columns, numbers[1] % columns};
    }
    block = Block::between(numbers[0], numbers[1], numbers[2], numbers[3]);
  }
  if (block.rows < 1 || block.row + block.rows > view.rows() || block.column + block.columns > view.columns()) {
    return {kDdeError};
  }
  DdeWriter out;
  const std::string all = text_of_screen(view);
  for (int row = 0; row < block.rows; ++row) {
    const int start = (block.row + row) * view.columns() + block.column;
    out.raw(row == 0 ? "" : "\r\n").raw(std::string_view(all).substr(static_cast<std::size_t>(start), static_cast<std::size_t>(block.columns)));
  }
  return {kDdeOk, out.byte(0).take()};
}

/// Return a key of the user. A key with a name has the name that the command
/// SENDKEY uses.
Bytes SessionTopic::key_data(std::uint32_t code, int format) {
  std::string text;
  const bool named = (code & kApiKey) != 0;
  if (named) {
    text = action_text(static_cast<Key>(code & 0xff));
    text = text.substr(1, text.size() - 2);  // Without the brackets.
  } else {
    Bytes bytes;
    page().append(bytes, static_cast<char32_t>(code));
    text.assign(bytes.begin(), bytes.end());
  }
  DdeWriter out;
  if (format == kDdeStructure) {
    out.word(named ? 1 : 0);
  }
  return out.text(text).take();
}

/// Return a click of the user.
Bytes SessionTopic::click_data(std::uint32_t code, int format) {
  const auto view = client_.look(letter_).value_or(ApiView{});
  const int position = static_cast<int>(code & 0xffff), columns = std::max(view.columns(), 1);
  const int button = (code & kLeftClick) != 0 ? 1 : (code & kMiddleClick) != 0 ? 2 : 3;
  const bool twice = (code & kDoubleClick) != 0;
  std::string word;
  if (click_text_ && position < view.size()) {
    // The text at the position, to the blanks at its two sides.
    const int first = position / columns * columns;
    const std::string row = text_of_screen(view).substr(static_cast<std::size_t>(first), static_cast<std::size_t>(columns));
    const auto at = static_cast<std::size_t>(position - first);
    if (row[at] != ' ') {
      const std::size_t before = row.rfind(' ', at);
      const std::size_t start = before == std::string::npos ? 0 : before + 1;
      word = row.substr(start, row.find(' ', at) - start);
    }
  }
  DdeWriter out;
  const int numbers[] = {position, position / columns, position % columns, view.size(), view.rows(), view.columns()};
  for (const int number : numbers) {
    format == kDdeStructure ? out.word(number) : out.digits(number).tab();
  }
  if (format == kDdeStructure) {
    out.word(button).word(twice ? 2 : 1);
  } else {
    out.byte(" LMR"[button]).tab().byte(twice ? 'D' : 'S').tab();
  }
  return out.text(word).take();
}

DdeAnswer SessionTopic::get(const DdeItem& item, int format) {
  constexpr int kNoCondition = 1, kNothing = 2;
  const std::string& name = item.name;
  const bool structure = format == kDdeStructure;
  if (links_only_ && link_of(links(), name) == nullptr) {
    return {kDdeError};
  }
  if (name == "CLOSE") {
    DdeWriter out;
    return {kDdeOk, structure ? out.word(closes_).take() : out.digits(closes_).byte(0).take()};
  }
  if (name == "KEYS") {
    return key_ ? DdeAnswer{kDdeOk, key_data(*key_, format)} : DdeAnswer{kNothing};
  }
  if (name == "MOUSE") {
    return click_ ? DdeAnswer{kDdeOk, click_data(*click_, format)} : DdeAnswer{kNothing};
  }
  const auto view = client_.look(letter_);
  if (!view) {
    return {kDdeError};
  }
  if (name == "PS") {
    return {kDdeOk, screen(*view, 0, view->size(), format, false)};
  }
  if (name == "OIA") {
    const std::string text = area_text(*view);
    return {kDdeOk, structure ? DdeWriter().raw(text).take() : DdeWriter().text(text).take()};
  }
  if (name == "EPS" || name == "STRING") {
    std::optional<Condition> condition = condition_;
    if (!item.parameters.empty()) {
      const auto first = item.number(0), second = item.number(1), third = item.number(2);
      condition.reset();
      if (name == "EPS" && first && second && third) {
        condition = {.start = *first, .length = *second, .field_only = *third != 0};
      } else if (name == "STRING" && first && second) {
        // This item has 1 for a search to the end, but EPSCOND has 0.
        const bool back = *second == 0;
        condition = {.start = *first, .length = back ? *first + 1 : view->size() - *first, .back = back, .text = item.text(2)};
      }
    }
    if (!condition) {
      return {kNoCondition};
    }
    return name == "EPS" ? part_of_screen(*view, *condition, format) : find(*view, *condition, format);
  }
  if (name == "FIELD") {
    return field(*view, item, format);
  }
  if (name == "SSTAT" || name == "TRIMRECT") {
    return structure ? DdeAnswer{kDdeBadFormat} : name == "SSTAT" ? status(*view) : rectangle(*view, item);
  }
  return {kDdeError};
}

// ---------------------------------------------------------------------------
// Links

std::optional<SessionTopic::Target> SessionTopic::target_of(const DdeItem& item) const {
  if (item.parameters.empty()) {
    return target_;
  }
  return Target{item.number(0).value_or(-1), item.number(2) == 0, item.text(3)};
}

int SessionTopic::start(Link& link) {
  const std::string& name = link.item.name;
  if (name == "TRIMRECT") {
    link.last = get(link.item, link.format).data;
    return link.format == kDdeStructure ? kDdeBadFormat : kDdeOk;
  }
  const auto watch = watch_of(link);
  if (!watch) {
    return kDdeError;
  }
  constexpr int kMostKeys = 1000;
  const int options = *watch == ApiWatch::Closing  ? kCloseRequest
                      : *watch == ApiWatch::Keys   ? kMostKeys
                      : *watch == ApiWatch::Clicks ? clicks_
                                                   : kScreenChange | kAreaChange;
  return client_.watch(letter_, *watch, options, true, {}) == ApiResult::Ok ? kDdeOk : kDdeError;
}

/// Stop the watch of a link if no other link uses it.
void SessionTopic::stop(const Link& link) {
  const auto watch = watch_of(link);
  const bool used = std::ranges::any_of(links(), [&](const Link& item) { return watch_of(item) == watch; });
  if (watch && !used) {
    client_.send(ApiOperation::Unwatch, letter_, static_cast<int>(*watch));
  }
}

void SessionTopic::look() {
  const auto events = [this](ApiWatch watch) { return client_.send(ApiOperation::Events, letter_, static_cast<int>(watch)).number; };
  if (link_of(links(), "CLOSE") != nullptr) {
    new_closes_ += events(ApiWatch::Closing) != 0 ? 1 : 0;
  }
  if (link_of(links(), "PS") == nullptr && link_of(links(), "OIA") == nullptr) {
    return;
  }
  if (const int changes = events(ApiWatch::Update); changes != 0) {
    for (Link& link : links()) {
      link.changed = link.changed || (changes & (link.item.name == "PS" ? kScreenChange : kAreaChange)) != 0;
    }
  }
}

std::optional<Bytes> SessionTopic::next(Link& link) {
  const std::string& name = link.item.name;
  if (name == "CLOSE") {
    if (new_closes_ == 0) {
      return std::nullopt;
    }
    closes_ = std::exchange(new_closes_, 0);
  } else if (name == "KEYS" || name == "MOUSE") {
    const bool click = name == "MOUSE";
    const ApiReply reply = client_.send(ApiOperation::NextKey, letter_, click ? 1 : 0);
    if (reply.result != ApiResult::Ok) {
      return std::nullopt;
    }
    (click ? click_ : key_) = static_cast<std::uint32_t>(reply.number);
  } else if (name == "TRIMRECT") {
    DdeAnswer answer = get(link.item, link.format);
    if (answer.data == link.last) {
      return std::nullopt;
    }
    link.last = answer.data;
    return std::move(answer.data);
  } else {
    if (!std::exchange(link.changed, false)) {
      return std::nullopt;
    }
    if (const auto target = name == "PS" ? target_of(link.item) : std::nullopt) {
      const auto view = client_.look(letter_);
      if (!view || target->start < 0 || target->start >= view->size()) {
        return std::nullopt;
      }
      const std::string found = text_of_screen(*view).substr(static_cast<std::size_t>(target->start), target->text.size());
      if (target->any_case ? !ascii::same(found, target->text) : found != target->text) {
        return std::nullopt;
      }
    }
  }
  // The parameters of PS are only for the link.
  DdeAnswer answer = get({.name = name}, link.format);
  return answer.code == kDdeOk ? std::optional(std::move(answer.data)) : std::nullopt;
}

// ---------------------------------------------------------------------------
// Data from the program

/// Set the condition for EPS, FIELD and STRING.
int SessionTopic::set_condition(ByteView data) {
  constexpr int kBadPosition = 1, kBadLength = 2, kBadFlag = 3, kBadDirection = 4;
  const auto session = client_.describe(letter_);
  DdeReader reader(data);
  Condition condition;
  condition.start = reader.word();
  condition.length = reader.word();
  const int direction = reader.word(), field_only = reader.word();
  if (!session || !reader.good()) {
    return kDdeError;
  }
  const int size = session->rows * session->columns;
  if (condition.start >= size) {
    return kBadPosition;
  }
  if (field_only > 1) {
    return kBadFlag;
  }
  if (field_only == 0 && direction > 1) {
    return kBadDirection;
  }
  condition.field_only = field_only == 1;
  condition.back = direction == 1;
  const int most = condition.back ? size : size - condition.start;
  if (!condition.field_only && (condition.length < 1 || condition.length > most)) {
    return kBadLength;
  }
  condition.text = reader.text();
  condition_ = condition;
  return kDdeOk;
}

/// Set the text that the next link for PS waits for.
int SessionTopic::set_target(ByteView data) {
  constexpr int kActive = 1, kBadPosition = 3, kBadLength = 4;
  const auto session = client_.describe(letter_);
  if (link_of(links(), "PS") != nullptr) {
    return kActive;
  }
  DdeReader reader(data, old_);
  Target target;
  target.start = reader.word();
  const int length = reader.word();
  target.any_case = !reader.flag();
  target.text = reader.text().substr(0, static_cast<std::size_t>(length));
  if (!session || !reader.good()) {
    return kDdeError;
  }
  const int size = session->rows * session->columns;
  if (target.start >= size) {
    return kBadPosition;
  }
  if (length == 0 || target.text.empty() || target.start + static_cast<int>(target.text.size()) > size) {
    return kBadLength;
  }
  target_ = std::move(target);
  return kDdeOk;
}

/// Move the cursor. Text is an offset, or a row and a column, as R1C1.
int SessionTopic::set_cursor(int format, ByteView data) {
  constexpr int kBadType = 1, kBadOffset = 2, kBadRow = 3, kBadColumn = 4;
  const auto session = client_.describe(letter_);
  if (!session) {
    return kDdeError;
  }
  DdeReader reader(data);
  int type = 0, first = 0, second = 0;
  if (format == kDdeStructure) {
    type = reader.word();
    first = reader.word();
    second = reader.word();
  } else {
    std::string text(ascii::trim(reader.text()));
    std::ranges::transform(text, text.begin(), [](char c) { return ascii::lower(c); });
    type = text.starts_with('r') ? 1 : 0;
    char end = 0;
    const int count = type == 1 ? std::sscanf(text.c_str(), "r%dc%d%c", &first, &second, &end)
                                : std::sscanf(text.c_str(), "%d%c", &first, &end);
    if (count != type + 1) {
      return kBadType;
    }
  }
  if (type > 1) {
    return kBadType;
  }
  if (type == 1 && (first < 0 || first >= session->rows)) {
    return kBadRow;
  }
  if (type == 1 && (second < 0 || second >= session->columns)) {
    return kBadColumn;
  }
  if (type == 0 && (first < 0 || first >= session->rows * session->columns)) {
    return kBadOffset;
  }
  const int position = type == 1 ? first * session->columns + second : first;
  return client_.send(ApiOperation::Point, letter_, position).result == ApiResult::Ok ? kDdeOk : kDdeError;
}

/// Select the clicks that the link MOUSE gets.
int SessionTopic::set_clicks(int format, ByteView data) {
  constexpr int kBadCharacter = 2;
  static constexpr std::pair<char, int> kLetters[] = {
      {'l', kLeftClick}, {'r', kRightClick}, {'m', kMiddleClick}, {'s', kSingleClick}, {'d', kDoubleClick}};
  DdeReader reader(data, old_);
  int clicks = clicks_;
  bool text = click_text_;
  if (format == kDdeStructure) {
    clicks = 0;
    for (const auto& [letter, bit] : kLetters) {
      clicks |= reader.flag() ? bit : 0;
    }
    text = reader.flag();
    if (!reader.good()) {
      return kDdeError;
    }
  } else {
    for (const char c : reader.text()) {
      const bool on = ascii::lower(c) != c;
      const auto found = std::ranges::find(kLetters, ascii::lower(c), &std::pair<char, int>::first);
      if (ascii::lower(c) == 't') {
        text = on;
      } else if (found == std::end(kLetters)) {
        return kBadCharacter;
      } else {
        clicks = on ? clicks | found->second : clicks & ~found->second;
      }
    }
  }
  clicks_ = clicks;
  click_text_ = text;
  if (Link* const link = link_of(links(), "MOUSE")) {
    return start(*link);
  }
  return kDdeOk;
}

/// Write text to the screen.
int SessionTopic::write(const DdeItem& item, int format, ByteView data) {
  constexpr int kBadPosition = 1, kBadLength = 2, kBadFlag = 3, kInhibited = 5;
  DdeReader reader(data);
  const bool structure = format == kDdeStructure;
  const int start = structure ? reader.word() : item.number(0).value_or(-1);
  const int field_only = structure ? reader.word() : item.number(1).value_or(0);
  std::string text = reader.text();
  const auto view = client_.look(letter_);
  if (!view || !reader.good()) {
    return kDdeError;
  }
  if (start < 0 || start >= view->size()) {
    return kBadPosition;
  }
  if (field_only < 0 || field_only > 1) {
    return kBadFlag;
  }
  if (text.empty()) {
    return kBadLength;
  }
  int space = view->size() - start;
  if (const int index = field_only == 1 ? view->field_at(start) : -1; index >= 0) {
    const ApiField& field = view->fields[static_cast<std::size_t>(index)];
    space = field.start + field.length - start;
  }
  const bool truncated = static_cast<int>(text.size()) > space;
  text.resize(std::min(text.size(), static_cast<std::size_t>(std::max(space, 0))));
  const ApiResult result = client_.send(ApiOperation::Write, letter_, start, 0, 0, utf8_of(text, page())).result;
  if (result != ApiResult::Ok) {
    return result == ApiResult::Locked || result == ApiResult::Busy ? kInhibited : kDdeError;
  }
  return truncated ? kDdeTruncated : kDdeOk;
}

/// Do the keys of the item KEYS. After an error of the operator, reset the
/// keyboard and try again.
int SessionTopic::press(ByteView data) {
  constexpr int kBadCount = 1, kBadType = 2, kMostTries = 16;
  DdeReader reader(data);
  const int type = reader.word();
  int tries = reader.word();
  if (!reader.good()) {
    return kDdeError;
  }
  if (type > 1) {
    return kBadType;
  }
  if (tries < 1 || tries > kMostTries) {
    return kBadCount;
  }
  const auto session = client_.describe(letter_);
  const std::string text = reader.text();
  std::vector<std::uint32_t> keys;
  if (type == 1) {
    auto codes = parse_mnemonics(text, '@', page(), session && session->type == SessionType::DisplayVt);
    if (!codes) {
      return kDdeError;
    }
    keys = std::move(*codes);
  } else {
    std::ranges::transform(text, std::back_inserter(keys), [&](char c) { return page().to_unicode(static_cast<std::uint8_t>(c)); });
  }
  constexpr auto kLongest = 60s;
  const auto end = system().transport().now() + kLongest;
  return start_work([this, keys, tries, end]() mutable -> std::optional<int> {
    for (;;) {
      const ApiReply reply = client_.press(letter_, keys);
      // A key that locked the keyboard had no function, thus keep it.
      const int refused = reply.result == ApiResult::Locked && reply.number > 0 ? 1 : 0;
      keys.erase(keys.begin(), keys.begin() + reply.number - refused);
      if (reply.result == ApiResult::Ok) {
        return kDdeOk;
      }
      if (reply.result == ApiResult::Busy) {
        return system().transport().now() < end ? std::nullopt : std::optional<int>(kDdeError);
      }
      if (reply.result != ApiResult::Locked || --tries == 0) {
        return kDdeError;
      }
      client_.press(letter_, {api_command(ApiCommand::ResetError)});
    }
  });
}

int SessionTopic::set(const DdeItem& item, int format, ByteView data) {
  const std::string& name = item.name;
  if (name == "CONV") {
    const auto session = client_.describe(letter_);
    return session ? convert_for_dde(system(), data, session->code_page) : kDdeConversionError;
  }
  if (links_only_ && name != "PSCOND" && name != "MOUSE") {
    return kDdeError;
  }
  if (name == "SETCURSOR" || name == "EPS" || name == "MOUSE") {
    return name == "EPS" ? write(item, format, data) : name == "MOUSE" ? set_clicks(format, data) : set_cursor(format, data);
  }
  if (name != "EPSCOND" && name != "PSCOND" && name != "KEYS") {
    return kDdeError;
  }
  if (format != kDdeStructure) {
    return kDdeBadFormat;
  }
  return name == "EPSCOND" ? set_condition(data) : name == "PSCOND" ? set_target(data) : press(data);
}

// ---------------------------------------------------------------------------
// Commands

int SessionTopic::execute(const std::string& command) {
  const std::string_view text = ascii::trim(command);
  if (links_only_ || !text.starts_with('[') || !text.ends_with(']')) {
    return kDdeError;
  }
  const auto item = DdeItem::parse(text.substr(1, text.size() - 2));
  if (!item || item->parameters.empty()) {
    return kDdeError;
  }
  const std::string& name = item->name;
  if (name == "WINDOW") {
    return change_window(*item);
  }
  if (name == "KEYBOARD") {
    const bool lock = ascii::same(item->text(0), "lock");
    if (!lock && !ascii::same(item->text(0), "unlock")) {
      return kDdeError;
    }
    const ApiResult result = client_.send(ApiOperation::Hold, letter_, lock ? 1 : 0).result;
    return result == ApiResult::Ok || (!lock && result == ApiResult::NoWatch) ? kDdeOk : kDdeError;
  }
  if (name == "SENDKEY") {
    return send_keys(*item);
  }
  if (name == "WAIT") {
    return play("[wait " + item->text(0) + "]\n");
  }
  return name == "SEND" || name == "RECEIVE" ? transfer(*item) : kDdeError;
}

/// Play the steps of a macro.
/// @param macro  The text in the code page of Windows.
int SessionTopic::play(const std::string& macro) {
  const std::string text = utf8_of(macro, page());
  const auto session = client_.describe(letter_);
  if (!session || session->playing || !Macro::read(text, false).error().empty() ||
      client_.send(ApiOperation::Play, letter_, 1, 0, 0, text).result != ApiResult::Ok) {
    return kDdeError;
  }
  return start_work([this]() -> std::optional<int> {
    const auto now = client_.describe(letter_);
    return now && now->playing ? std::nullopt : std::optional<int>(now && !now->macro_failed ? kDdeOk : kDdeError);
  });
}

/// Do the command SENDKEY: texts, names of keys and macros.
int SessionTopic::send_keys(const DdeItem& item) {
  std::string macro;
  for (const DdeItem::Parameter& parameter : item.parameters) {
    std::string text = parameter.text;
    std::erase_if(text, [](char c) { return c == '\r' || c == '\n'; });
    const bool is_macro = ascii::same(std::string_view(text).substr(0, 6), "macro ");
    macro += parameter.quoted ? '"' + text + '"' : is_macro ? text : '[' + text + ']';
    macro += '\n';
  }
  return play(macro);
}

int SessionTopic::change_window(const DdeItem& item) {
  const std::string action = ascii::lower(item.text(0));
  if (action == "cngname") {
    return client_.send(ApiOperation::Rename, letter_, static_cast<int>(ApiName::Window), 0, 0, utf8_of(item.text(1), page())).result ==
                   ApiResult::Ok
               ? kDdeOk
               : kDdeError;
  }
  static constexpr std::pair<std::string_view, int> kActions[] = {{"hide", ApiWindow::kInvisible},
                                                                  {"restore", ApiWindow::kRestored},
                                                                  {"maximize", ApiWindow::kMaximized},
                                                                  {"minimize", ApiWindow::kMinimized},
                                                                  {"show", ApiWindow::kVisible}};
  const auto found = std::ranges::find(kActions, action, &std::pair<std::string_view, int>::first);
  if (found == std::end(kActions)) {
    return kDdeError;
  }
  ApiWindow window;
  window.flags = found->second;
  return client_.set_window(letter_, window) == ApiResult::Ok ? kDdeOk : kDdeError;
}

int SessionTopic::transfer(const DdeItem& item) {
  const auto text = [&](std::size_t index) { return utf8_of(item.text(index), page()); };
  const ApiResult result = client_.send(ApiOperation::Transfer, letter_, item.name == "SEND" ? 1 : 0, 0, 0,
                                        transfer_command(text(0), text(1), text(2))).result;
  if (result != ApiResult::Ok) {
    return kDdeError;
  }
  return start_work([this]() -> std::optional<int> {
    const ApiProgress progress = client_.progress(letter_);
    if (progress.state == ApiProgress::State::Running) {
      return std::nullopt;
    }
    return progress.state == ApiProgress::State::Complete ? kDdeOk : kDdeError;
  });
}

// ---------------------------------------------------------------------------
// The conversation for structured fields

class FieldsTopic final : public DdeTopic {
 public:
  FieldsTopic(DdeSystem& system, char letter) : DdeTopic(system), client_(system.transport(), system.new_client()), letter_(letter) {}
  ~FieldsTopic() override {
    if (device_) {
      client_.send(ApiOperation::CloseFields, letter_, *device_);
    }
  }
  bool ended() override { return !client_.describe(letter_); }

 protected:
  DdeAnswer get(const DdeItem& item, int format) override {
    constexpr int kNothing = 2;
    if (item.name != "SF") {
      return {kDdeError};
    }
    return format != kDdeStructure ? DdeAnswer{kDdeBadFormat} : last_ ? DdeAnswer{kDdeOk, *last_} : DdeAnswer{kNothing};
  }

  int set(const DdeItem& item, int format, ByteView data) override {
    constexpr int kBadLength = 2;
    if (format != kDdeStructure) {
      return kDdeBadFormat;
    }
    DdeReader reader(data);
    if (item.name == "SFCOND") {
      return open(reader);
    }
    if (item.name != "SF" || !device_) {
      return kDdeError;
    }
    constexpr std::size_t kWorkArea = 8;
    const auto length = static_cast<std::size_t>(reader.word());
    reader.skip(kWorkArea);
    if (length == 0 || length > reader.rest().size()) {
      return kBadLength;
    }
    const ByteView fields = reader.rest().first(length);
    const ApiResult result = client_.send(ApiRequest{.operation = ApiOperation::SendFields, .session = letter_,
                                                     .numbers = {*device_}, .data = Bytes(fields.begin(), fields.end())}).result;
    return result == ApiResult::Ok ? kDdeOk : kDdeError;
  }

  int start(Link& link) override {
    constexpr int kNoCondition = 3;
    return link.format != kDdeStructure ? kDdeBadFormat : link.item.name != "SF" ? kDdeError : device_ ? kDdeOk : kNoCondition;
  }

  std::optional<Bytes> next(Link&) override {
    constexpr int kLargest = 0xffff;
    const ApiReply reply = client_.send(ApiOperation::TakeFields, letter_, *device_, 0, kLargest);
    if (reply.result != ApiResult::Ok) {
      return std::nullopt;
    }
    const std::size_t length = std::min(reply.data.size(), space_);
    last_ = DdeWriter().word(static_cast<int>(length)).take();
    last_->insert(last_->end(), reply.data.begin(), reply.data.begin() + static_cast<std::ptrdiff_t>(length));
    return last_;
  }

 private:
  /// Use the query reply of the program.
  int open(DdeReader& reader) {
    constexpr int kBadReply = 1, kBadLength = 2, kInUse = 3, kActive = 4;
    if (device_) {
      return kActive;
    }
    const auto space = static_cast<std::size_t>(reader.word()), length = static_cast<std::size_t>(reader.word());
    if (space == 0 || length == 0 || length > reader.rest().size()) {
      return kBadLength;
    }
    const ByteView query = reader.rest().first(length);
    const ApiReply reply = client_.send(ApiRequest{.operation = ApiOperation::OpenFields, .session = letter_,
                                                   .data = Bytes(query.begin(), query.end())});
    if (reply.result != ApiResult::Ok) {
      return reply.result == ApiResult::InUse ? kInUse : reply.result == ApiResult::BadParameter ? kBadReply : kDdeError;
    }
    device_ = reply.number;
    space_ = space;
    return kDdeOk;
  }

  ApiClient client_;
  char letter_;
  std::optional<int> device_;
  std::size_t space_ = 0;       ///< The size of the buffer of the program.
  std::optional<Bytes> last_;  ///< The last data from the host.
};

}  // namespace

std::unique_ptr<DdeTopic> make_dde_topic(DdeSystem& system, std::string_view topic, bool old) {
  if (ascii::same(topic, "system")) {
    return std::make_unique<SystemTopic>(system);
  }
  /// The start of a name. The letter of the session comes after it.
  struct Kind {
    std::string_view name;
    bool more;  ///< An underscore and a text of the program come after the letter.
  };
  static constexpr Kind kSession = {"session", false}, kLinks = {"sess", true}, kFields = {"lu", true};
  for (const Kind* kind : {&kSession, &kLinks, &kFields}) {
    const std::size_t size = kind->name.size();
    if (topic.size() <= size || !ascii::same(topic.substr(0, size), kind->name) ||
        (kind->more ? topic.size() < size + 2 || topic[size + 1] != '_' : topic.size() != size + 1)) {
      continue;
    }
    const char letter = static_cast<char>(ascii::lower(topic[size]) - 32);
    ApiClient client(system.transport(), 0);
    ApiResult result = ApiResult::Ok;
    const auto session = client.describe(letter, &result);
    if (!session || !session->permitted) {
      return nullptr;
    }
    if (kind != &kFields) {
      return std::make_unique<SessionTopic>(system, letter, old, kind == &kLinks);
    }
    return session->type == SessionType::Display3270 ? std::make_unique<FieldsTopic>(system, letter) : nullptr;
  }
  return nullptr;
}

}  // namespace openpcomm
