// SPDX-License-Identifier: AGPL-3.0-only
// The names of the objects and of their members are from the public manual of
// the Host Access Class Library.
#include "openpcomm/script.h"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

/// Return a letter in lower case. The language of the system has no effect.
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

/// Return true if two texts are the same except for the case.
bool same(std::string_view a, std::string_view b) {
  return std::ranges::equal(a, b, {}, lower, lower);
}

/// Return the characters of UTF-8 text.
std::u32string characters_of(std::string_view text, bool any_case = false) {
  std::u32string out;
  while (!text.empty()) {
    const char32_t c = take_utf8(text);
    out += any_case && c < 0x80 ? static_cast<char32_t>(lower(static_cast<char>(c))) : c;
  }
  return out;
}

/// Return characters as UTF-8.
std::string to_text(std::u32string_view characters) {
  std::string out;
  for (const char32_t c : characters) {
    append_utf8(out, c);
  }
  return out;
}

/// Return all characters of a screen, row after row.
std::u32string screen_characters(const Screen& screen, bool any_case = false) {
  std::u32string out;
  for (const std::u32string& row : screen.characters({0, 0, screen.rows(), screen.columns()})) {
    out += row;
  }
  if (any_case) {
    std::ranges::transform(out, out.begin(), [](char32_t c) {
      return c < 0x80 ? static_cast<char32_t>(lower(static_cast<char>(c))) : c;
    });
  }
  return out;
}

/// Make a member from a member function.
/// @tparam kFunction  The function of the object.
template <auto kFunction>
struct Member;
template <typename Object, ScriptResult (Object::*kFunction)(ScriptCall&)>
struct Member<kFunction> {
  static ScriptResult use(ScriptObject& self, ScriptCall& call) { return (static_cast<Object&>(self).*kFunction)(call); }
};
template <auto kFunction>
constexpr ScriptMember method(std::string_view name) {
  return {name, false, &Member<kFunction>::use};
}
template <auto kFunction>
constexpr ScriptMember property(std::string_view name) {
  return {name, true, &Member<kFunction>::use};
}

const ScriptResult kStopped{{}, "The script stopped."};

// ---------------------------------------------------------------------------
// The members that all objects of a session have

class SessionPart : public ScriptObject {
 public:
  explicit SessionPart(ScriptHost& host) : host_(host) {}

 protected:
  /// Return a list with the members of this class and of a derived class.
  static std::vector<ScriptMember> with_base(std::initializer_list<ScriptMember> own) {
    std::vector<ScriptMember> out = {
        method<&SessionPart::set_connection>("SetConnectionByName"),
        method<&SessionPart::set_connection>("SetConnectionByHandle"),
        method<&SessionPart::start>("StartCommunication"),
        method<&SessionPart::stop>("StopCommunication"),
        property<&SessionPart::name>("Name"),
        property<&SessionPart::handle>("Handle"),
        property<&SessionPart::type>("ConnType"),
        property<&SessionPart::yes>("Started"),
        property<&SessionPart::yes>("APIEnabled"),
        property<&SessionPart::connected>("CommStarted"),
        property<&SessionPart::connected>("Ready"),
    };
    out.insert(out.end(), own);
    return out;
  }

  /// Use the session and return a value from it.
  /// @param get  A function that returns the value.
  template <typename Get>
  ScriptResult from_session(Get get) {
    ScriptResult out;
    return host_.with_session([&](Session& session) { out.value = get(session); }) ? out : kStopped;
  }

  /// Wait for a condition.
  /// @param call     The arguments.
  /// @param timeout  The number of the argument with the time in
  ///                 milliseconds. Without it, there is no limit.
  /// @param input    The number of the argument that is true to wait also until
  ///                 the keyboard is not locked, or -1.
  /// @param done     The condition: a function with the session.
  /// @return True, or false if the time ended.
  template <typename Done>
  ScriptResult wait(const ScriptCall& call, std::size_t timeout, int input, Done done) {
    constexpr int kNoLimit = -1;
    const int limit = call.number(timeout, kNoLimit);
    const auto start = host_.now();
    const bool ready = input >= 0 && call.flag(static_cast<std::size_t>(input));
    bool found = false;
    while (host_.with_session([&](Session& session) {
      found = (found || done(session));
    })) {
      if (found && (!ready || is_ready())) {
        return {true};
      }
      if (limit >= 0 && host_.now() - start >= std::chrono::milliseconds(limit)) {
        return {false};
      }
      if (!host_.sleep(std::chrono::milliseconds(20))) {
        break;
      }
    }
    return kStopped;
  }

  /// Return true if the keyboard is not locked.
  bool is_ready() {
    bool ready = false;
    host_.with_session([&](Session& session) { ready = session.info().inhibit == Inhibit::None; });
    return ready;
  }

  /// Play a macro until it ends.
  /// @param start  Starts the player. It returns false if there is an error.
  ScriptResult play(const std::function<bool(MacroPlayer&, Session&)>& start) {
    MacroPlayer player(host_.macro_owner());
    bool good = false;
    bool operates = host_.with_session([&](Session& session) { good = start(player, session); });
    while (operates && good) {
      operates = host_.with_session([&](Session& session) { player.run(session, host_.now()); });
      if (const auto question = player.question()) {
        const auto answer = host_.ask("The macro needs a text for this field.", question->hidden);
        if (!answer) {
          return kStopped;
        }
        player.answer(*answer);
      } else if (!player.playing()) {
        break;
      } else if (!host_.sleep(std::chrono::milliseconds(20))) {
        return kStopped;
      }
    }
    return operates ? ScriptResult{{}, player.error()} : kStopped;
  }

  ScriptHost& host_;

 private:
  ScriptResult name(ScriptCall&) { return {host_.session_name()}; }
  ScriptResult handle(ScriptCall&) { return {own_handle()}; }
  ScriptResult yes(ScriptCall&) { return {true}; }
  ScriptResult type(ScriptCall&) {
    return from_session([](const Session& session) -> std::string {
      switch (session.keyboard()) {
        case KeyboardType::Keyboard5250: return "DISP5250";
        case KeyboardType::KeyboardVt: return "ASCII";
        default: return "DISP3270";
      }
    });
  }
  ScriptResult connected(ScriptCall&) {
    return from_session([](const Session& session) { return session.info().inhibit != Inhibit::NotConnected; });
  }
  ScriptResult start(ScriptCall&) { return host_.set_connected(true) ? ScriptResult{} : kStopped; }
  ScriptResult stop(ScriptCall&) { return host_.set_connected(false) ? ScriptResult{} : kStopped; }
  /// A script can use only its own session.
  ScriptResult set_connection(ScriptCall& call) {
    const bool good = same(call.text(0), host_.session_name()) || call.number(0, -1) == own_handle();
    return good ? ScriptResult{} : ScriptResult{{}, "In this version, a script can use only its own session."};
  }
  /// Return the number of the session: the code of its letter.
  int own_handle() const { return host_.session_name().empty() ? 0 : host_.session_name().front(); }
};

// ---------------------------------------------------------------------------
// The screen

class PresentationSpace : public SessionPart {
 public:
  using SessionPart::SessionPart;

  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_base({
        property<&PresentationSpace::rows>("NumRows"),
        property<&PresentationSpace::columns>("NumCols"),
        property<&PresentationSpace::cursor_row>("CursorPosRow"),
        property<&PresentationSpace::cursor_column>("CursorPosCol"),
        method<&PresentationSpace::set_cursor>("SetCursorPos"),
        method<&PresentationSpace::send_keys>("SendKeys"),
        method<&PresentationSpace::set_text>("SetText"),
        method<&PresentationSpace::get_text>("GetText"),
        method<&PresentationSpace::get_rectangle>("GetTextRect"),
        method<&PresentationSpace::search>("SearchText"),
        method<&PresentationSpace::start_macro>("StartMacro"),
        method<&PresentationSpace::wait_time>("Wait"),
        method<&PresentationSpace::cancel_waits>("CancelWaits"),
        method<&PresentationSpace::wait_cursor<false>>("WaitForCursor"),
        method<&PresentationSpace::wait_cursor<true>>("WaitWhileCursor"),
        method<&PresentationSpace::wait_text<false>>("WaitForString"),
        method<&PresentationSpace::wait_text<true>>("WaitWhileString"),
        method<&PresentationSpace::wait_rectangle<false>>("WaitForStringInRect"),
        method<&PresentationSpace::wait_rectangle<true>>("WaitWhileStringInRect"),
        method<&PresentationSpace::wait_attribute<false>>("WaitForAttrib"),
        method<&PresentationSpace::wait_attribute<true>>("WaitWhileAttrib"),
    });
    return list;
  }

  ScriptResult start_macro(ScriptCall& call) {
    return play([&](MacroPlayer& player, Session& session) { return player.start(call.text(0), session); });
  }

 private:
  /// Return the position for a row and a column.
  /// @param index  The number of the argument with the row.
  /// @return No value if they are not on the screen.
  static std::optional<int> position(const ScriptCall& call, std::size_t index, const Screen& screen) {
    const int row = call.number(index), column = call.number(index + 1);
    const bool good = row >= 1 && row <= screen.rows() && column >= 1 && column <= screen.columns();
    return good ? std::optional((row - 1) * screen.columns() + column - 1) : std::nullopt;
  }

  ScriptResult rows(ScriptCall&) {
    return from_session([](const Session& session) { return session.screen().rows(); });
  }
  ScriptResult columns(ScriptCall&) {
    return from_session([](const Session& session) { return session.screen().columns(); });
  }
  ScriptResult cursor_row(ScriptCall&) {
    return from_session([](const Session& s) { return s.screen().cursor() / s.screen().columns() + 1; });
  }
  ScriptResult cursor_column(ScriptCall&) {
    return from_session([](const Session& s) { return s.screen().cursor() % s.screen().columns() + 1; });
  }

  /// Move the cursor to the place in two arguments, if the script gives them.
  /// @param index  The number of the argument with the row.
  ScriptResult move(const ScriptCall& call, std::size_t index) {
    if (!call.has(index)) {
      return {};
    }
    bool good = false;
    const bool operates = host_.with_session([&](Session& session) {
      if (const auto place = position(call, index, session.screen())) {
        session.point(*place);
        good = true;
      }
    });
    return !operates ? kStopped : good ? ScriptResult{} : ScriptResult{{}, "The place is not on the screen."};
  }
  ScriptResult set_cursor(ScriptCall& call) { return move(call, 0); }

  ScriptResult send_keys(ScriptCall& call) {
    if (ScriptResult moved = move(call, 1); !moved.error.empty()) {
      return moved;
    }
    const std::string keys = call.text(0);
    return play([&](MacroPlayer& player, Session&) { return player.start_keys(keys); });
  }

  ScriptResult set_text(ScriptCall& call) {
    const std::string text = call.text(0);
    bool good = true;
    const bool operates = host_.with_session([&](Session& session) {
      const int cursor = session.screen().cursor();
      const auto place = call.has(1) ? position(call, 1, session.screen()) : cursor;
      good = place.has_value();
      if (good) {
        session.point(*place);
        session.paste(text, {.stop_at_protected = true, .wrap = true});
        session.point(cursor);
      }
    });
    return !operates ? kStopped : good ? ScriptResult{} : ScriptResult{{}, "The place is not on the screen."};
  }

  ScriptResult get_text(ScriptCall& call) {
    return from_session([&](const Session& session) {
      const int start = call.has(0) ? position(call, 0, session.screen()).value_or(0) : 0;
      const int length = call.number(2, session.screen().size());
      return to_text(screen_characters(session.screen()).substr(start, std::max(length, 0)));
    });
  }

  /// Return the block between two corners in four arguments.
  /// @param index  The number of the first argument.
  static Block block(const ScriptCall& call, std::size_t index, const Screen& screen) {
    const auto number = [&](std::size_t at, int last) { return std::clamp(call.number(at), 1, last) - 1; };
    return Block::between(number(index, screen.rows()), number(index + 1, screen.columns()),
                          number(index + 2, screen.rows()), number(index + 3, screen.columns()));
  }
  ScriptResult get_rectangle(ScriptCall& call) {
    return from_session([&](const Session& session) {
      std::string out;
      for (const std::u32string& row : session.screen().characters(block(call, 0, session.screen()))) {
        out += to_text(row);
      }
      return out;
    });
  }

  /// Find a text. The arguments are the text, the direction, the row and the
  /// column. The direction 2 goes back from the place.
  ScriptResult search(ScriptCall& call) {
    call.arguments.resize(4);
    return from_session([&](const Session& session) {
      const Screen& screen = session.screen();
      const bool back = call.number(1, 1) == 2;
      const auto start = position(call, 2, screen);
      const std::u32string all = screen_characters(screen), wanted = characters_of(call.text(0));
      const std::size_t found = back ? all.rfind(wanted, start ? *start : all.size()) : all.find(wanted, start.value_or(0));
      if (found == std::u32string::npos) {
        return false;
      }
      call.arguments[2] = static_cast<int>(found) / screen.columns() + 1;
      call.arguments[3] = static_cast<int>(found) % screen.columns() + 1;
      call.outputs = {2, 3};
      return true;
    });
  }

  ScriptResult wait_time(ScriptCall& call) {
    return host_.sleep(std::chrono::milliseconds(std::max(call.number(0), 0))) ? ScriptResult{} : kStopped;
  }
  ScriptResult cancel_waits(ScriptCall&) { return {}; }

  template <bool kWhile>
  ScriptResult wait_cursor(ScriptCall& call) {
    return wait(call, 2, 3, [&](const Session& session) {
      return (position(call, 0, session.screen()) == session.screen().cursor()) != kWhile;
    });
  }

  template <bool kWhile>
  ScriptResult wait_text(ScriptCall& call) {
    const bool any_case = call.has(5) && !call.flag(5);
    const std::u32string wanted = characters_of(call.text(0), any_case);
    return wait(call, 3, 4, [&, wanted, any_case](const Session& session) {
      const std::u32string all = screen_characters(session.screen(), any_case);
      const auto place = position(call, 1, session.screen());
      const bool found = place ? all.compare(static_cast<std::size_t>(*place), wanted.size(), wanted) == 0
                               : all.find(wanted) != std::u32string::npos;
      return found != kWhile;
    });
  }

  template <bool kWhile>
  ScriptResult wait_rectangle(ScriptCall& call) {
    const bool any_case = call.has(7) && !call.flag(7);
    const std::u32string wanted = characters_of(call.text(0), any_case);
    return wait(call, 5, 6, [&, wanted, any_case](const Session& session) {
      std::u32string all;
      for (const std::u32string& row : session.screen().characters(block(call, 1, session.screen()))) {
        all += characters_of(to_text(row), any_case);
      }
      return (all.find(wanted) != std::u32string::npos) != kWhile;
    });
  }

  /// Read an attribute: a number, or hexadecimal digits with or without an h.
  static int attribute(const ScriptCall& call, std::size_t index, int fallback) {
    if (!call.has(index) || !std::holds_alternative<std::string>(call.arguments[index])) {
      return call.number(index, fallback);
    }
    const std::string text = call.text(index);
    int value = fallback;
    std::from_chars(text.data(), text.data() + text.size(), value, 16);
    return value;
  }

  /// Wait for a field attribute. The bits are the ones of a 3270 attribute.
  template <bool kWhile>
  ScriptResult wait_attribute(ScriptCall& call) {
    const int wanted = attribute(call, 2, 0), mask = attribute(call, 3, 0xff);
    constexpr int kFieldPlane = 3;
    if (call.number(4, kFieldPlane) != kFieldPlane) {
      return {{}, "This version knows only the field plane of an attribute."};
    }
    return wait(call, 5, 6, [&, wanted, mask](const Session& session) {
      const FieldScreen* fields = session.fields();
      const auto place = position(call, 0, session.screen());
      const bool found = fields != nullptr && place && *place < fields->size() && fields->is_attribute(*place) &&
                         ((fields->field_attribute(*place) ^ wanted) & mask) == 0;
      return found != kWhile;
    });
  }
};

// ---------------------------------------------------------------------------
// The operator information area

class InformationArea : public SessionPart {
 public:
  using SessionPart::SessionPart;

  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_base({
        property<&InformationArea::inhibited>("InputInhibited"),
        property<&InformationArea::insert>("InsertMode"),
        property<&InformationArea::message>("MessageWaiting"),
        property<&InformationArea::communication_error>("CommErrorReminder"),
        property<&InformationArea::numeric>("Numeric"),
        property<&InformationArea::alphanumeric>("Alphanumeric"),
        method<&InformationArea::wait_application>("WaitForAppAvailable"),
        method<&InformationArea::wait_application>("WaitForSystemAvailable"),
        method<&InformationArea::wait_input>("WaitForInputReady"),
        method<&InformationArea::wait_transition>("WaitForTransition"),
        method<&InformationArea::cancel_waits>("CancelWaits"),
    });
    return list;
  }

 private:
  ScriptResult inhibited(ScriptCall&) {
    return from_session([](const Session& session) {
      switch (session.info().inhibit) {
        case Inhibit::None: return 0;
        case Inhibit::Wait:
        case Inhibit::System: return 1;
        case Inhibit::NotConnected: return 2;
        default: return 5;
      }
    });
  }
  ScriptResult insert(ScriptCall&) {
    return from_session([](const Session& session) { return session.info().insert; });
  }
  ScriptResult message(ScriptCall&) {
    return from_session([](const Session& session) { return session.info().message_waiting; });
  }
  ScriptResult communication_error(ScriptCall&) {
    return from_session([](const Session& session) { return session.info().inhibit == Inhibit::NotConnected; });
  }
  /// Return true if the field of the cursor accepts only numbers.
  static bool is_numeric(const Session& session) {
    const FieldScreen* fields = session.fields();
    const auto field = fields != nullptr ? fields->field_at(fields->cursor()) : std::nullopt;
    return field && field->is_numeric;
  }
  ScriptResult numeric(ScriptCall&) { return from_session(is_numeric); }
  ScriptResult alphanumeric(ScriptCall&) {
    return from_session([](const Session& session) { return !is_numeric(session); });
  }

  ScriptResult wait_application(ScriptCall& call) {
    return wait(call, 0, -1, [](const Session& session) {
      return session.info().inhibit != Inhibit::NotConnected && !session.screen().text().empty();
    });
  }
  ScriptResult wait_input(ScriptCall& call) {
    return wait(call, 0, -1, [](const Session& session) { return session.info().inhibit == Inhibit::None; });
  }
  /// Wait for a change of the information area.
  ScriptResult wait_transition(ScriptCall& call) {
    std::optional<Inhibit> first;
    return wait(call, 1, -1, [&first](const Session& session) {
      const Inhibit now = session.info().inhibit;
      first = first.value_or(now);
      return now != *first;
    });
  }
  ScriptResult cancel_waits(ScriptCall&) { return {}; }
};

// ---------------------------------------------------------------------------
// The session and the global names

class SessionObject : public SessionPart {
 public:
  explicit SessionObject(ScriptHost& host)
      : SessionPart(host), space_(std::make_shared<PresentationSpace>(host)),
        area_(std::make_shared<InformationArea>(host)) {}

  std::span<const ScriptMember> members() const override {
    static const std::vector<ScriptMember> list = with_base({
        property<&SessionObject::space>("autECLPS"),
        property<&SessionObject::area>("autECLOIA"),
    });
    return list;
  }
  /// Play a macro and wait for its end.
  ScriptResult play_macro(ScriptCall& call) { return space_->start_macro(call); }

 private:
  ScriptResult space(ScriptCall&) { return {space_}; }
  ScriptResult area(ScriptCall&) { return {area_}; }

  std::shared_ptr<PresentationSpace> space_;
  std::shared_ptr<InformationArea> area_;
};

class Globals : public ScriptObject {
 public:
  explicit Globals(ScriptHost& host) : host_(host), session_(std::make_shared<SessionObject>(host)) {}

  std::span<const ScriptMember> members() const override {
    static constexpr ScriptMember kList[] = {
        property<&Globals::session>("autECLSession"),
        property<&Globals::session_name>("ThisSessionName"),
        method<&Globals::play_macro>("autECLMacro"),
    };
    return kList;
  }

 private:
  ScriptResult session(ScriptCall&) { return {session_}; }
  ScriptResult session_name(ScriptCall&) { return {host_.session_name()}; }
  ScriptResult play_macro(ScriptCall& call) { return session_->play_macro(call); }

  ScriptHost& host_;
  std::shared_ptr<SessionObject> session_;
};

}  // namespace

// ---------------------------------------------------------------------------
// The public parts

int ScriptCall::number(std::size_t index, int fallback) const {
  if (!has(index)) {
    return fallback;
  }
  const ScriptValue& value = arguments[index];
  if (const auto* whole = std::get_if<int>(&value)) {
    return *whole;
  }
  if (const auto* real = std::get_if<double>(&value)) {
    constexpr double kLimit = 2147483647.0;
    return std::isfinite(*real) ? static_cast<int>(std::lround(std::clamp(*real, -kLimit, kLimit))) : fallback;
  }
  if (const auto* logical = std::get_if<bool>(&value)) {
    return *logical ? 1 : 0;
  }
  int out = fallback;
  if (const auto* text = std::get_if<std::string>(&value)) {
    std::from_chars(text->data(), text->data() + text->size(), out);
  }
  return out;
}

std::string ScriptCall::text(std::size_t index) const {
  if (!has(index)) {
    return {};
  }
  const ScriptValue& value = arguments[index];
  if (const auto* text = std::get_if<std::string>(&value)) {
    return *text;
  }
  if (const auto* real = std::get_if<double>(&value); real != nullptr && *real != std::floor(*real)) {
    std::string out = std::to_string(*real);
    return out.substr(0, out.find_last_not_of('0') + 1);
  }
  return std::to_string(number(index));
}

std::optional<std::size_t> ScriptObject::find(std::string_view name) const {
  const auto all = members();
  const auto found = std::ranges::find_if(all, [name](const ScriptMember& item) { return same(item.name, name); });
  return found == all.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - all.begin()));
}

std::shared_ptr<ScriptObject> make_script_globals(ScriptHost& host) { return std::make_shared<Globals>(host); }

Script Script::read(const std::string& bytes) {
  const std::string text = Macro::text_of(bytes);
  Script out;
  bool in_header = false;
  int number = 0;
  for (std::size_t start = 0; start < text.size();) {
    const std::size_t end = std::min(text.find('\n', start), text.size());
    std::string line = text.substr(start, end - start);
    line.erase(line.find_last_not_of(" \t\r") + 1);
    start = end + 1;
    ++number;
    const std::size_t equals = line.find('=');
    if (same(line, "[PCOMM SCRIPT HEADER]")) {
      in_header = true;
    } else if (same(line, "[PCOMM SCRIPT SOURCE]")) {
      out.source = text.substr(std::min(start, text.size()));
      out.first_line = number + 1;
      break;
    } else if (in_header && same(line.substr(0, equals), "LANGUAGE") && equals != std::string::npos) {
      out.language = line.substr(equals + 1);
      std::ranges::transform(out.language, out.language.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
    } else if (in_header && same(line.substr(0, equals), "DESCRIPTION") && equals != std::string::npos) {
      out.description = line.substr(equals + 1);
    }
  }
  return out;
}

std::string Script::line_of(const Action& action) const {
  const bool is_lua = language == "LUA";
  const auto* macro = std::get_if<RunMacro>(&action);
  const auto* typed = std::get_if<TypeText>(&action);
  std::string out = macro != nullptr ? "autECLMacro(\"" : "autECLSession.autECLPS.SendKeys(\"";
  for (const char c : macro != nullptr ? macro->name : typed != nullptr ? typed->text : action_text(action, false)) {
    if (const auto code = static_cast<unsigned char>(c); code < 0x20) {
      const std::string number = std::to_string(code);
      out += is_lua ? "\\" + std::string(3 - number.size(), '0') + number : "\" & Chr(" + number + ") & \"";
    } else if (c == '"' || (c == '\\' && is_lua)) {
      out += is_lua ? '\\' : '"';
      out += c;
    } else {
      out += c;
      // SendKeys uses this character for the names of keys.
      if (c == '[' && typed != nullptr) {
        out += c;
      }
    }
  }
  return out + "\")";
}

}  // namespace openpcomm
