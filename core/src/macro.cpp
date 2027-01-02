// SPDX-License-Identifier: AGPL-3.0-only
// The steps come from the public manuals of IBM Personal Communications and
// from public examples of macro files. The steps label, run and express are
// our own, because no public document has their form.
#include "openpcomm/macro.h"

#include <algorithm>
#include <charconv>
#include <utility>

#include "openpcomm/ascii.h"
#include "file_text.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

using std::chrono::milliseconds;

/// The units of a wait step.
constexpr std::pair<std::string_view, int> kUnits[] = {
    {"msec", 1},         {"millisecond", 1},  {"milliseconds", 1}, {"sec", 1000},       {"second", 1000},
    {"seconds", 1000},   {"minute", 60'000},  {"minutes", 60'000}, {"hour", 3'600'000}, {"hours", 3'600'000},
};

/// The wait steps that have only a name.
constexpr std::pair<std::string_view, WaitStep::Subject> kStates[] = {
    {"app", WaitStep::Subject::Application},
    {"sys", WaitStep::Subject::System},
    {"trn", WaitStep::Subject::Transition},
    {"inp inh", WaitStep::Subject::Input},
};

/// Reads the parts of one line from left to right.
class LineReader {
 public:
  explicit LineReader(std::string_view text) : rest_(ascii::trim(text)) {}

  /// Return true at the end of the line.
  bool at_end() const { return rest_.empty(); }
  /// Remove a word or a sign if it is the next part.
  /// @return False if the next part is different.
  bool take(std::string_view word) {
    const bool found = rest_.size() >= word.size() && ascii::same(rest_.substr(0, word.size()), word);
    if (found) {
      skip(word.size());
    }
    return found;
  }
  /// Remove the letters and digits at the start and return them.
  std::string_view word() {
    std::size_t length = 0;
    while (length < rest_.size() && (is_digit(rest_[length]) || (ascii::lower(rest_[length]) >= 'a' &&
                                                                 ascii::lower(rest_[length]) <= 'z'))) {
      ++length;
    }
    const std::string_view out = rest_.substr(0, length);
    skip(length);
    return out;
  }
  /// Remove a number and return it.
  std::optional<int> number() {
    int value = 0;
    const auto result = std::from_chars(rest_.data(), rest_.data() + rest_.size(), value);
    if (result.ec != std::errc{} || value < 0) {
      return std::nullopt;
    }
    skip(static_cast<std::size_t>(result.ptr - rest_.data()));
    return value;
  }
  /// Remove a text in double quotes and return it.
  std::optional<std::string> quoted() {
    const std::size_t end = rest_.starts_with('"') ? rest_.find('"', 1) : std::string_view::npos;
    if (end == std::string_view::npos) {
      return std::nullopt;
    }
    std::string out(rest_.substr(1, end - 1));
    skip(end + 1);
    return out;
  }

 private:
  static bool is_digit(char c) { return c >= '0' && c <= '9'; }
  void skip(std::size_t count) { rest_ = ascii::trim(rest_.substr(count)); }

  std::string_view rest_;
};

/// Read the part of a wait step after the word wait.
/// @return No value if the text has an error.
std::optional<WaitStep> read_wait(std::string_view text) {
  WaitStep out;
  const std::string lower = ascii::lower(ascii::trim(text));
  if (const auto state = std::ranges::find(kStates, lower, &std::pair<std::string_view, WaitStep::Subject>::first);
      state != std::end(kStates)) {
    out.subject = state->second;
    return out;
  }
  LineReader line(text);
  if (const auto count = line.number()) {
    const std::string unit = ascii::lower(line.word());
    const auto found = std::ranges::find(kUnits, unit, &std::pair<std::string_view, int>::first);
    if (found == std::end(kUnits)) {
      return std::nullopt;
    }
    out.time = milliseconds(static_cast<std::int64_t>(*count) * found->second);
    if (line.at_end()) {
      return out;
    }
  }
  out.inverse = line.take("while");
  if (!out.inverse && !line.take("until")) {
    return std::nullopt;
  }
  if (line.take("cursor")) {
    out.subject = WaitStep::Subject::Cursor;
  } else if (line.take("fieldattribute")) {
    out.subject = WaitStep::Subject::Attribute;
    line.word();  // The value of the attribute.
  } else if (auto words = line.quoted(); words && !words->empty()) {
    out.subject = WaitStep::Subject::Text;
    out.text = std::move(*words);
    if (line.at_end()) {
      return out;
    }
  } else {
    return std::nullopt;
  }
  const bool has_place = line.take("at");
  if (has_place && out.subject == WaitStep::Subject::Text && line.take("cursor") && line.at_end()) {
    out.subject = WaitStep::Subject::Prompt;
    return out;
  }
  if (!has_place || !line.take("(")) {
    return std::nullopt;
  }
  const auto row = line.number();
  const bool comma = line.take(",");
  const auto column = line.number();
  if (!row || !comma || !column || *row < 1 || *column < 1 || !line.take(")") || !line.at_end()) {
    return std::nullopt;
  }
  out.row = *row;
  out.column = *column;
  return out;
}

/// Return the text after the first word of a line.
/// @param line  The line, without spaces at its ends.
/// @param word  The word in lower case.
/// @return No value if the line starts with a different word.
std::optional<std::string_view> after_word(std::string_view line, std::string_view word) {
  if (line.size() <= word.size() || !ascii::same(line.substr(0, word.size()), word) ||
      (line[word.size()] != ' ' && line[word.size()] != '\t')) {
    return std::nullopt;
  }
  return ascii::trim(line.substr(word.size()));
}

/// Return the characters of UTF-8 text.
std::u32string characters_of(std::string_view text) {
  std::u32string out;
  while (!text.empty()) {
    out += take_utf8(text);
  }
  return out;
}

/// Return true if the screen has a text.
/// @param row, column  The place, from 1. 0 is each place.
bool has_text(const Screen& screen, const std::string& text, int row, int column) {
  const std::u32string wanted = characters_of(text);
  if (row > 0) {
    const Block place{row - 1, column - 1, 1, static_cast<int>(wanted.size())};
    return row <= screen.rows() && column <= screen.columns() && screen.characters(place).front() == wanted;
  }
  std::u32string all;
  for (const std::u32string& line : screen.characters({0, 0, screen.rows(), screen.columns()})) {
    all += line;
  }
  return all.find(wanted) != std::u32string::npos;
}

/// Return the characters before the cursor in its row.
/// @param count  The number of characters, or -1 for all.
std::u32string before_cursor(const Screen& screen, int count) {
  const int column = screen.cursor() % screen.columns();
  const int length = count < 0 ? column : std::min(count, column);
  return length == 0 ? std::u32string()
                     : screen.characters({screen.cursor() / screen.columns(), column - length, 1, length}).front();
}

/// Return the text before the cursor in its row, without the spaces at its
/// ends.
std::string prompt_of(const Screen& screen) {
  std::string out;
  for (const char32_t character : before_cursor(screen, -1)) {
    append_utf8(out, character);
  }
  return std::string(ascii::trim(out));
}

/// Return true if the keyboard is locked until the host does something.
bool waits_for_host(Inhibit inhibit) {
  return inhibit == Inhibit::NotConnected || inhibit == Inhibit::Wait || inhibit == Inhibit::System ||
         inhibit == Inhibit::Hold;
}

}  // namespace

bool is_script(const std::string& bytes) {
  return ascii::lower(decode_text(bytes)).find("[pcomm script") != std::string::npos;
}

// ---------------------------------------------------------------------------
// Macro

Macro Macro::read(const std::string& bytes, bool controls) {
  Macro out;
  const std::string text = decode_text(bytes);
  int number = 0;
  for (std::string_view rest = text; !rest.empty() && out.error_.empty();) {
    const std::size_t end = std::min(rest.find('\n'), rest.size());
    std::string_view line = rest.substr(0, end);
    rest.remove_prefix(std::min(end + 1, rest.size()));
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    out.read_line(line, ++number, controls);
  }
  for (const MacroStep& step : out.steps_) {
    if (const auto* jump = std::get_if<GotoStep>(&step.what);
        jump != nullptr && out.error_.empty() && out.find(jump->label) == nullptr) {
      out.error_ = "Line " + std::to_string(step.line) + ": there is no label " + jump->label + ".";
    }
  }
  return out;
}

Macro Macro::from_keys(std::string_view text) {
  Macro out;
  std::string typed;
  const auto add = [&out](Action action) {
    MacroStep& step = out.steps_.emplace_back();
    step.line = 1;
    step.what = std::move(action);
  };
  const auto end_text = [&] {
    if (!typed.empty()) {
      add(TypeText{std::exchange(typed, {})});
    }
  };
  while (!text.empty() && out.error_.empty()) {
    const std::size_t end = text.find(']');
    if (text.front() != '[' || text.starts_with("[[") || end == std::string_view::npos) {
      typed += text.front();
      text.remove_prefix(text.starts_with("[[") ? 2 : 1);
      continue;
    }
    const std::string_view name = text.substr(1, end - 1);
    if (ascii::same(name, "space")) {
      typed += ' ';
    } else if (const auto function = function_from_name(name)) {
      end_text();
      add(std::visit([](auto value) { return Action(value); }, *function));
    } else {
      out.error_ = "There is no key with the name [" + std::string(name) + "].";
    }
    text.remove_prefix(end + 1);
  }
  end_text();
  return out;
}

std::string Macro::text_of(const std::string& bytes) { return decode_text(bytes); }

const Macro::Label* Macro::find(const std::string& name) const {
  const auto found = std::ranges::find_if(labels_, [&](const Label& item) { return ascii::same(item.name, name); });
  return found == labels_.end() ? nullptr : &*found;
}

std::size_t Macro::after_label(const std::string& name) const { return find(name)->step; }

/// Read a step in brackets, and add it.
/// @param name    The text between the brackets.
/// @param number  The number of the line.
/// @return False if the step is not known.
bool Macro::read_brackets(std::string_view name, int number) {
  MacroStep step{number, {}};
  if (const auto condition = after_word(name, "wait")) {
    const auto wait = read_wait(*condition);
    if (!wait) {
      return false;
    }
    step.what = *wait;
  } else if (ascii::same(name, "pause")) {
    step.what = WaitStep{.time = milliseconds(1000)};
  } else if (ascii::same(name, "input") || ascii::same(name, "input nd")) {
    step.what = AskStep{name.size() > 5};
  } else if (const auto function = function_from_name(name)) {
    step.what = std::visit([](auto value) { return Action(value); }, *function);
  } else {
    return false;
  }
  steps_.push_back(std::move(step));
  return true;
}

/// Read one line, and add its steps.
/// @param line      The line without its end.
/// @param number    Its number, from 1.
/// @param controls  Refer to read().
void Macro::read_line(std::string_view line, int number, bool controls) {
  const auto add = [&](auto what) { steps_.push_back({number, std::move(what)}); };
  std::string_view plain = ascii::trim(line);
  const auto fail = [&] {
    error_ = "Line " + std::to_string(number) + ": this version does not know the step " + std::string(plain) + ".";
  };
  // A line can have more than one step in brackets.
  while (true) {
    while (line.starts_with(' ') || line.starts_with('\t')) {
      line.remove_prefix(1);
    }
    // The closing quote of a text is not necessary, and spaces before the end
    // of the line are a part of the text.
    if (line.starts_with('"')) {
      std::string text(line);
      if (text.size() == 1 || !text.ends_with('"')) {
        text += '"';
      }
      add(parse_action(text, controls));
      return;
    }
    plain = ascii::trim(line);
    if (plain.empty() || plain.starts_with(';')) {
      return;
    }
    if (!plain.starts_with('[')) {
      break;
    }
    const std::size_t end = plain.find(']');
    if (end == std::string_view::npos || !read_brackets(ascii::trim(plain.substr(1, end - 1)), number)) {
      fail();
      return;
    }
    line = plain.substr(end + 1);
  }
  const std::size_t equals = plain.find('=');
  const std::string_view key = ascii::trim(plain.substr(0, equals));
  if (equals != std::string_view::npos && steps_.empty() && key.find_first_of(" \t'") == std::string_view::npos) {
    // The lines before the first step tell about the file.
    if (ascii::same(key, "description")) {
      description_ = ascii::trim(plain.substr(equals + 1));
    }
  } else if (const auto condition = after_word(plain, "wait")) {
    if (const auto wait = read_wait(*condition)) {
      add(*wait);
    } else {
      fail();
    }
  } else if (const auto target = after_word(plain, "goto")) {
    add(GotoStep{std::string(*target)});
  } else if (const auto name = after_word(plain, "label")) {
    labels_.push_back({std::string(*name), steps_.size()});
  } else if (const auto command = after_word(plain, "run")) {
    add(RunStep{std::string(*command)});
  } else if (const auto application = after_word(plain, "express")) {
    add(ExpressStep{std::string(*application)});
  } else if (Action action = parse_action(plain, controls); !std::holds_alternative<UnknownAction>(action)) {
    add(std::move(action));
  } else {
    fail();
  }
}

// ---------------------------------------------------------------------------
// MacroPlayer

bool MacroPlayer::start(const std::string& name, Session& session) {
  stop();
  error_.clear();
  return open(name, session);
}

bool MacroPlayer::start_text(const std::string& name, const std::string& text, Session& session) {
  stop();
  error_.clear();
  return open_text(name, text, session);
}

bool MacroPlayer::start_keys(std::string_view text) {
  stop();
  Macro macro = Macro::from_keys(text);
  error_ = macro.error();
  if (!error_.empty()) {
    return false;
  }
  frames_.push_back({{}, std::move(macro)});
  return true;
}

void MacroPlayer::stop() {
  frames_.clear();
  question_.reset();
  answer_.reset();
  wait_start_.reset();
  typed_ = 0;
}

/// Read a macro and play it next.
/// @return False if there is an error. Then no macro plays.
bool MacroPlayer::open(const std::string& name, Session& session) {
  constexpr std::size_t kMaxFrames = 32;
  if (frames_.size() == kMaxFrames) {
    fail("Too many macros start other macros.");
    return false;
  }
  const auto text = owner_.load_macro(name);
  if (!text) {
    fail("There is no macro with the name " + name + ".");
    return false;
  }
  return open_text(name, *text, session);
}

/// Play the content of a macro file next.
/// @return False if there is an error. Then no macro plays.
bool MacroPlayer::open_text(const std::string& name, const std::string& text, Session& session) {
  if (is_script(text)) {
    fail("The file " + name + " is a script and not a macro.");
    return false;
  }
  Macro macro = Macro::read(text, session.keyboard() == KeyboardType::KeyboardVt);
  name_ = name;
  if (!macro.error().empty()) {
    const std::string error = macro.error();
    stop();
    error_ = "Macro " + name + ". " + error;
    return false;
  }
  frames_.push_back({name, std::move(macro)});
  return true;
}

/// Stop because of an error.
/// @param reason  A sentence for the user.
void MacroPlayer::fail(const std::string& reason) {
  error_ = reason;
  if (!frames_.empty()) {
    const Frame& frame = frames_.back();
    name_ = frame.name;
    // Keys from a script have no name and no lines.
    error_ = frame.name.empty() ? reason
                                : "Macro " + frame.name + ". Line " +
                                      std::to_string(frame.macro.steps()[frame.next].line) + ": " + reason;
  }
  stop();
}

void MacroPlayer::answer(const std::string& text) {
  question_.reset();
  answer_ = text;
}

void MacroPlayer::run(Session& session, Clock::time_point now) {
  // A loop without a wait step must not stop the program.
  constexpr int kMaxSteps = 100;
  for (int i = 0; i < kMaxSteps && playing() && !question_; ++i) {
    if (frames_.back().next == frames_.back().macro.steps().size()) {
      frames_.pop_back();
      continue;
    }
    if (step(session, now) == Result::Wait) {
      return;
    }
  }
}

/// Do the next step.
/// @return Result::Wait if the same step must run again later.
MacroPlayer::Result MacroPlayer::step(Session& session, Clock::time_point now) {
  const std::size_t level = frames_.size();
  // The step can start a macro, which moves the frames.
  const auto what = frames_.back().macro.steps()[frames_.back().next].what;
  Result result = Result::Done;
  if (const auto* action = std::get_if<Action>(&what)) {
    result = act(*action, session);
  } else if (const auto* condition = std::get_if<WaitStep>(&what)) {
    result = wait(*condition, session, now);
  } else if (const auto* jump = std::get_if<GotoStep>(&what)) {
    frames_.back().next = frames_.back().macro.after_label(jump->label);
    return Result::Done;
  } else if (const auto* program = std::get_if<RunStep>(&what)) {
    if (!owner_.run_program(program->command)) {
      fail("The program did not start.");
    }
  } else if (const auto* ask = std::get_if<AskStep>(&what)) {
    if (answer_) {
      result = type(*answer_, session);
    } else if (const auto blocked = not_ready(session)) {
      result = *blocked;
    } else {
      question_ = *ask;
      result = Result::Wait;
    }
  } else if (const auto* express = std::get_if<ExpressStep>(&what)) {
    session.set_express_application(express->application);
  }
  if (result == Result::Done && playing()) {
    ++frames_[level - 1].next;
    answer_.reset();
    wait_start_.reset();
    typed_ = 0;
  }
  return result;
}

/// Look if the session accepts input.
/// @return No value if it does.
std::optional<MacroPlayer::Result> MacroPlayer::not_ready(const Session& session) {
  const Inhibit inhibit = session.info().inhibit;
  if (inhibit == Inhibit::None) {
    return std::nullopt;
  }
  if (waits_for_host(inhibit)) {
    return Result::Wait;
  }
  fail("The keyboard is locked, because the screen does not accept the input.");
  return Result::Stopped;
}

/// Do an action that a key can also have.
MacroPlayer::Result MacroPlayer::act(const Action& action, Session& session) {
  if (const auto* key = std::get_if<Key>(&action)) {
    // Reset removes an error, and the interrupt keys operate while the host works.
    const bool urgent = *key == Key::Reset || *key == Key::Attention || *key == Key::SysReq;
    const Inhibit inhibit = session.info().inhibit;
    if (!urgent || inhibit == Inhibit::NotConnected) {
      if (const auto blocked = not_ready(session)) {
        return *blocked;
      }
    }
    session.key(*key);
  } else if (const auto* text = std::get_if<TypeText>(&action)) {
    return type(text->text, session);
  } else if (const auto* command = std::get_if<Command>(&action)) {
    if (*command == Command::StopMacro) {
      stop();
    } else {
      owner_.do_command(*command);
    }
  } else if (const auto* macro = std::get_if<RunMacro>(&action)) {
    open(macro->name, session);
  }
  return Result::Done;
}

/// Type a text. The session can lock the keyboard in the middle of it.
MacroPlayer::Result MacroPlayer::type(const std::string& text, Session& session) {
  while (typed_ < text.size()) {
    if (const auto blocked = not_ready(session)) {
      return *blocked;
    }
    std::string_view rest = std::string_view(text).substr(typed_);
    session.type(take_utf8(rest));
    typed_ = text.size() - rest.size();
  }
  return Result::Done;
}

/// Look if a wait step is complete.
/// @param now  The time.
MacroPlayer::Result MacroPlayer::wait(const WaitStep& step, const Session& session, Clock::time_point now) {
  if (!wait_start_) {
    wait_start_ = now;
  }
  const Screen& screen = session.screen();
  const Inhibit inhibit = session.info().inhibit;
  const int position = (step.row - 1) * screen.columns() + step.column - 1;
  bool found = false;
  switch (step.subject) {
    case WaitStep::Subject::Nothing: break;
    case WaitStep::Subject::Application: found = inhibit != Inhibit::NotConnected && !screen.text().empty(); break;
    case WaitStep::Subject::System:
    case WaitStep::Subject::Input:
      if (!waits_for_host(inhibit) && inhibit != Inhibit::None) {
        return *not_ready(session);
      }
      found = inhibit == Inhibit::None;
      break;
    case WaitStep::Subject::Transition: found = inhibit != Inhibit::NotConnected && inhibit != Inhibit::Wait; break;
    case WaitStep::Subject::Cursor: found = screen.cursor() == position; break;
    case WaitStep::Subject::Text: found = has_text(screen, step.text, step.row, step.column); break;
    case WaitStep::Subject::Prompt: found = prompt_of(screen).ends_with(ascii::trim(step.text)); break;
    case WaitStep::Subject::Attribute: {
      const FieldScreen* fields = session.fields();
      found = fields != nullptr && position < fields->size() && fields->is_attribute(position);
      break;
    }
  }
  if (step.subject != WaitStep::Subject::Nothing && found != step.inverse) {
    return Result::Done;
  }
  return step.time && now - *wait_start_ >= *step.time ? Result::Done : Result::Wait;
}

// ---------------------------------------------------------------------------
// MacroRecorder

namespace {

/// Return true if a key only changes the text in the field of the cursor.
bool edits_field(Key key) {
  constexpr Key kKeys[] = {Key::Backspace, Key::Delete,          Key::Insert,     Key::Left,
                           Key::Right,     Key::EraseEndOfField, Key::EraseField, Key::DeleteWord};
  return std::ranges::find(kKeys, key) != std::end(kKeys);
}

/// Return true if a host without fields usually changes the screen after a
/// key.
bool sends_text(Key key) {
  return key == Key::Enter || key == Key::KeypadEnter || key == Key::PreviousScreen || key == Key::NextScreen ||
         (key >= Key::F1 && key <= Key::UserF20) || (key >= Key::KeypadPf1 && key <= Key::KeypadPf4);
}

/// Return the line of a macro that types a text.
/// @param controls  True for a VT session.
std::string text_line(const std::string& text, bool controls) {
  std::string line = action_text(TypeText{text}, controls);
  // The closing quote is necessary only if a reader can lose the last character.
  if (!text.ends_with(' ') && !text.ends_with('"')) {
    line.pop_back();
  }
  return line;
}

}  // namespace

MacroRecorder::MacroRecorder(const std::string& description, std::string express_application)
    : express_(std::move(express_application)) {
  write("Description =" + description);
  if (!express_.empty()) {
    write("express " + express_);
  }
  write("[wait app]");
}

void MacroRecorder::pause(bool paused, const Session& session) {
  if (paused && !paused_) {
    end_text(session);
  }
  paused_ = paused;
}

/// Write the wait steps before the first input on a screen.
/// @param cursor  The position of the cursor when the input starts.
void MacroRecorder::start_step(const Session& session, int cursor) {
  const Wait wait = std::exchange(wait_, Wait::None);
  if (wait == Wait::None) {
    return;
  }
  user_line_ = 0;
  write("[wait inp inh]");
  const Screen& screen = session.screen();
  if (session.fields() == nullptr) {
    // The prompt can be in a different row the next time.
    const std::string prompt = prompt_of(screen);
    if (!prompt.empty() && prompt.find('"') == std::string::npos) {
      write("wait 10 sec until \"" + prompt + "\" at cursor");
      return;
    }
  }
  if (wait == Wait::Answer) {
    write("wait 10 sec until cursor at (" + std::to_string(cursor / screen.columns() + 1) + "," +
          std::to_string(cursor % screen.columns() + 1) + ")");
  }
}

/// Write the characters that the user typed.
void MacroRecorder::end_text(const Session& session) {
  const std::u32string typed = std::exchange(text_, {});
  const bool corrected = std::exchange(corrected_, false);
  bool secret = std::exchange(secret_, false);
  if (session.fields() == nullptr && (typed.size() > 1 || (corrected && !typed.empty()))) {
    // A host that does not show the characters asked for a password.
    secret = before_cursor(session.screen(), static_cast<int>(typed.size())) != typed;
  }
  const bool controls = session.keyboard() == KeyboardType::KeyboardVt;
  if (secret && !express_.empty()) {
    write(text_line(")PSS.WD(", controls));
    if (user_line_ != 0) {
      lines_[user_line_] = text_line(")USR.ID(", controls);
    }
  } else if (secret) {
    write("[input nd]");
  } else if (!typed.empty()) {
    std::string text;
    for (const char32_t character : typed) {
      append_utf8(text, character);
    }
    user_line_ = lines_.size();
    write(text_line(text, controls));
  }
}

void MacroRecorder::before_type(const Session& session, char32_t character) {
  if (paused_) {
    return;
  }
  constexpr char32_t kBackspace = 0x08, kDelete = 0x7f;
  if (character == kBackspace || character == kDelete) {
    before_key(session, Key::Backspace);
    return;
  }
  start_step(session, session.screen().cursor());
  const FieldScreen* fields = session.fields();
  const bool hidden = fields != nullptr && fields->hides_input();
  if (hidden != secret_ || character < 0x20) {
    end_text(session);
  }
  if (hidden) {
    secret_ = true;
  } else if (character < 0x20) {
    write(text_line(std::string(1, static_cast<char>(character)), true));
    wait_ = character == U'\r' ? Wait::Answer : wait_;
  } else {
    text_ += character;
  }
}

void MacroRecorder::before_key(const Session& session, Key key) {
  if (paused_) {
    return;
  }
  start_step(session, session.screen().cursor());
  const FieldScreen* fields = session.fields();
  if (secret_ && fields != nullptr && fields->hides_input() && edits_field(key)) {
    return;
  }
  if (key == Key::Backspace && !text_.empty()) {
    text_.pop_back();
    corrected_ = true;
    return;
  }
  end_text(session);
  write(action_text(key));
  if (fields == nullptr && sends_text(key)) {
    wait_ = Wait::Answer;
  }
}

void MacroRecorder::after_input(const Session& session) {
  if (!paused_ && session.info().inhibit == Inhibit::Wait) {
    // The last character of a field can also send the screen.
    end_text(session);
    wait_ = Wait::Answer;
  }
}

void MacroRecorder::after_mouse(const Session& session, int old_cursor) {
  const Screen& screen = session.screen();
  if (paused_ || session.fields() == nullptr || screen.cursor() == old_cursor) {
    return;
  }
  start_step(session, old_cursor);
  end_text(session);
  const int rows = screen.cursor() / screen.columns() - old_cursor / screen.columns();
  const int columns = screen.cursor() % screen.columns() - old_cursor % screen.columns();
  const auto move = [this](int count, Key before, Key after) {
    for (int i = 0; i < std::abs(count); ++i) {
      write(action_text(count < 0 ? before : after));
    }
  };
  move(rows, Key::Up, Key::Down);
  move(columns, Key::Left, Key::Right);
}

void MacroRecorder::add(const Action& action, const Session& session) {
  if (!paused_) {
    start_step(session, session.screen().cursor());
    end_text(session);
    write(action_text(action, session.keyboard() == KeyboardType::KeyboardVt));
  }
}

std::string MacroRecorder::finish(const Session& session) {
  if (!paused_) {
    end_text(session);
  }
  std::string out;
  for (const std::string& line : lines_) {
    out += line + "\r\n";
  }
  return out;
}

}  // namespace openpcomm
