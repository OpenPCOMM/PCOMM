// SPDX-License-Identifier: AGPL-3.0-only
// The names in the files come from the public programming manual of IBM
// Personal Communications, in its table of key functions for DDE. Names
// that are not in that table are our own.
#include "openpcomm/action.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <deque>
#include <vector>

#include "openpcomm/ascii.h"
#include "file_text.h"
#include "openpcomm/utf8.h"

namespace openpcomm {

namespace {

constexpr NamedAction kActions[] = {
    {"enter", "Enter", Key::Enter, kOnAll},
    {"clear", "Clear", Key::Clear, kOnFields},
    {"sys attn", "Attention", Key::Attention, kOnFields},
    {"sys req", "System request", Key::SysReq, kOnFields},
    {"reset", "Reset", Key::Reset, kOnFields},
    {"up", "Cursor up", Key::Up, kOnAll},
    {"down", "Cursor down", Key::Down, kOnAll},
    {"left", "Cursor left", Key::Left, kOnAll},
    {"right", "Cursor right", Key::Right, kOnAll},
    {"fast up", "Cursor up, fast", Key::FastUp, kOnFields},
    {"fast down", "Cursor down, fast", Key::FastDown, kOnFields},
    {"fast left", "Cursor left, fast", Key::FastLeft, kOnFields},
    {"fast right", "Cursor right, fast", Key::FastRight, kOnFields},
    {"home", "Home", Key::Home, kOnFields},
    {"tab field", "Tab to the next field", Key::Tab, kOnAll},
    {"backtab", "Tab to the field before", Key::BackTab, kOnAll},
    {"tab word", "Tab to the next word", Key::NextWord, kOnFields},
    {"backtab word", "Tab to the word before", Key::PreviousWord, kOnFields},
    {"end field", "End of the field", Key::EndOfField, kOnFields},
    {"newline", "New line", Key::NewLine, kOnAll},
    {"backspace", "Backspace", Key::Backspace, kOnAll},
    {"insert", "Insert", Key::Insert, kOnFields},
    {"delete char", "Delete a character", Key::Delete, kOnFields},
    {"delete word", "Delete a word", Key::DeleteWord, kOnFields},
    {"erase eof", "Erase to the end of the field", Key::EraseEndOfField, kOnFields},
    {"erase field", "Erase the field", Key::EraseField, kOnFields},
    {"erase input", "Erase all input", Key::EraseInput, kOnFields},
    {"dup", "Dup", Key::Duplicate, kOnFields},
    {"field mark", "Field mark", Key::FieldMark, kOnFields},
    {"cursor select", "Cursor select", Key::CursorSelect, kOnFields},
    {"screen reverse", "Reverse the screen (Arabic and Hebrew)", Key::ScreenReverse, kOnFields},
    {"field reverse", "Reverse the field (Arabic and Hebrew)", Key::FieldReverse, kOnFields},
    {"pa1", "PA1", Key::Pa1, kOnFields},
    {"pa2", "PA2", Key::Pa2, kOnFields},
    {"pa3", "PA3", Key::Pa3, kOnFields},
    {"field exit", "Field Exit", Key::FieldExit, kOn5250},
    {"field +", "Field +", Key::FieldPlus, kOn5250},
    {"field -", "Field -", Key::FieldMinus, kOn5250},
    {"help", "Help", Key::Help, kOn5250 | kOnVt},
    {"host print", "Print on the host", Key::Print, kOn5250},
    {"roll up", "Roll up", Key::RollUp, kOn5250},
    {"roll down", "Roll down", Key::RollDown, kOn5250},
    {"test request", "Test request", Key::TestRequest, kOn5250},
    // VT keys.
    {"vt find", "Find", Key::Find, kOnVt},
    {"vt insert", "Insert here", Key::Insert, kOnVt},
    {"vt remove", "Remove", Key::Delete, kOnVt},
    {"vt select", "Select", Key::Select, kOnVt},
    {"vt prev", "Previous screen", Key::PreviousScreen, kOnVt},
    {"vt next", "Next screen", Key::NextScreen, kOnVt},
    {"vt hold", "Hold screen", Key::HoldScreen, kOnVt},
    {"vt compose", "Compose", Key::Compose, kOnVt},
    {"vt escape", "Escape", Key::Escape, kOnVt},
    {"vt break", "Break", Key::Break, kOnVt},
    {"vt answerback", "Answerback", Key::Answerback, kOnVt},
    {"vt edit", "Local editing on or off", Key::EditMode, kOnVt},
    {"vt clear page", "Erase the page (local editing)", Key::EraseInput, kOnVt},
    {"vt numpad minus", "Keypad -", Key::KeypadMinus, kOnVt},
    {"vt numpad comma", "Keypad ,", Key::KeypadComma, kOnVt},
    {"vt numpad period", "Keypad .", Key::KeypadPeriod, kOnVt},
    {"vt numpad enter", "Keypad Enter", Key::KeypadEnter, kOnVt},
    // Functions of the program.
    {"edit-copy", "Copy", Command::Copy, kOnAll},
    {"edit-copy append", "Copy and append", Command::CopyAppend, kOnAll},
    {"edit-copy link", "Copy a link", Command::CopyLink, kOnAll},
    {"edit-cut", "Cut", Command::Cut, kOnFields},
    {"edit-paste", "Paste", Command::Paste, kOnAll},
    {"edit-paste next", "Paste the remainder", Command::PasteNext, kOnAll},
    {"edit-undo", "Undo", Command::Undo, kOnFields},
    {"edit-clear", "Clear the selected text", Command::ClearText, kOnFields},
    {"edit-select all", "Select all", Command::SelectAll, kOnAll},
    {"mark up", "Select up", Command::MarkUp, kOnAll},
    {"mark down", "Select down", Command::MarkDown, kOnAll},
    {"mark left", "Select left", Command::MarkLeft, kOnAll},
    {"mark right", "Select right", Command::MarkRight, kOnAll},
    {"move up", "Move the selection up", Command::MoveMarkUp, kOnAll},
    {"move down", "Move the selection down", Command::MoveMarkDown, kOnAll},
    {"move left", "Move the selection left", Command::MoveMarkLeft, kOnAll},
    {"move right", "Move the selection right", Command::MoveMarkRight, kOnAll},
    {"unmark", "Remove the selection", Command::Unmark, kOnAll},
    {"alt cursor", "Change the cursor shape", Command::CursorShape, kOnAll},
    {"cursor blink", "Cursor blink on or off", Command::CursorBlink, kOnAll},
    {"rule", "Rule lines", Command::RuleLines, kOnAll},
    {"local copy", "Print the screen", Command::PrintScreen, kOnAll},
    {"record", "Record a macro", Command::RecordMacro, kOnAll},
    {"play", "Play a macro", Command::PlayMacro, kOnAll},
    {"macro pause", "Pause the macro", Command::PauseMacro, kOnAll},
    {"quit", "Stop the macro", Command::StopMacro, kOnAll},
    {"keypad", "Show the keypad", Command::ShowKeypad, kOnAll},
    {"jump next", "Go to the next session", Command::NextSession, kOnAll},
    {"rtm", "Response time monitor", Command::ResponseTime, kOnFields},
    {"fullscreen", "Full screen on or off", Command::FullScreen, kOnAll},
    {"menu bar", "Show or hide the menu bar", Command::MenuBar, kOnAll},
    {"popup menu", "Show a menu at the pointer", Command::PopupMenu, kOnAll},
    {"scroll up", "Show older rows", Command::ScrollUp, kOnVt},
    {"scroll down", "Show newer rows", Command::ScrollDown, kOnVt},
};

/// Keys with numbers.
struct Series {
  std::string_view name;
  std::string_view label;
  Key first;
  int first_number;
  int count;
  std::uint8_t keyboards;
};
constexpr Series kSeries[] = {
    {"pf", "PF", Key::Pf1, 1, 24, kOnFields},
    {"vt pf", "PF", Key::KeypadPf1, 1, 4, kOnVt},
    {"vt f", "F", Key::F1, 1, 20, kOnVt},
    {"vt user f", "User F", Key::UserF1, 1, 20, kOnVt},
    {"vt numpad ", "Keypad ", Key::Keypad0, 0, 10, kOnVt},
};

/// Other names that files can contain: short names of the keyboard of a
/// 3270, and names that have a different form in the VT keyboard.
constexpr std::pair<std::string_view, std::string_view> kAliases[] = {
    {"page up", "roll down"}, {"page down", "roll up"}, {"device cancel", "quit"},
    {"vt user 12", "vt user f12"}, {"tab", "tab field"}, {"attn", "sys attn"}, {"sysreq", "sys req"},
    {"delete", "delete char"}, {"eraseeof", "erase eof"}, {"erinp", "erase input"}, {"worddel", "delete word"},
    {"fldext", "field exit"}, {"field+", "field +"}, {"field-", "field -"}, {"fieldmark", "field mark"},
    {"crsel", "cursor select"}, {"wordright", "tab word"}, {"wordleft", "backtab word"}, {"eof", "end field"},
    {"fastup", "fast up"}, {"fastdown", "fast down"}, {"fastleft", "fast left"}, {"fastright", "fast right"},
    {"pause", "macro pause"}, {"test", "test request"}, {"print", "host print"}, {"pageup", "roll down"}, {"pagedn", "roll up"},
    {"jump", "jump next"}, {"change screen", "jump next"}, {"response time", "rtm"},
    {"instog", "insert"}, {"printhost", "host print"}, {"printps", "local copy"}, {"printpc", "local copy"},
};

/// Return a name in lower case. A hyphen between two words becomes a space.
std::string plain_name(std::string_view name) {
  std::string out = ascii::lower(ascii::trim(name));
  for (std::size_t i = 1; i + 1 < out.size(); ++i) {
    if (out[i] == '-' && out[i - 1] != ' ' && out[i + 1] != ' ') {
      out[i] = ' ';
    }
  }
  return out;
}

/// The list of all functions. It owns the names of the keys with numbers.
struct Catalog {
  std::vector<NamedAction> items{std::begin(kActions), std::end(kActions)};
  std::deque<std::string> names;

  Catalog() {
    for (const Series& series : kSeries) {
      for (int i = 0; i < series.count; ++i) {
        const std::string number = std::to_string(series.first_number + i);
        const std::string& name = names.emplace_back(std::string(series.name) + number);
        const std::string& label = names.emplace_back(std::string(series.label) + number);
        items.push_back({name, label, static_cast<Key>(static_cast<int>(series.first) + i), series.keyboards});
      }
    }
  }
};

/// Find the names of a function.
const NamedAction* find_named(const std::variant<Key, Command>& function) {
  const auto all = named_actions();
  const auto found = std::ranges::find(all, function, &NamedAction::function);
  return found == all.end() ? nullptr : &*found;
}

/// Read text with control characters, for example #M for Return. Two #
/// characters are one #.
std::string read_controls(std::string_view text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char next = i + 1 < text.size() ? text[i + 1] : '\0';
    if (text[i] != '#' || (next != '#' && (next < '?' || next > '~'))) {
      out += text[i];
      continue;
    }
    out += next == '#' ? '#' : next == '?' ? '\x7f' : static_cast<char>(next & 0x1f);
    ++i;
  }
  return out;
}

/// Write text with control characters. This is the opposite of read_controls().
std::string write_controls(std::string_view text) {
  std::string out;
  for (const char c : text) {
    if (c == '#') {
      out += "##";
    } else if (c == '\x7f') {
      out += "#?";
    } else if (static_cast<unsigned char>(c) < 0x20) {
      out += {'#', static_cast<char>(c + 0x40)};
    } else {
      out += c;
    }
  }
  return out;
}

/// Puts two kinds of functions together for std::visit.
template <typename... T>
struct Overloaded : T... {
  using T::operator()...;
};

}  // namespace

std::span<const NamedAction> named_actions() {
  static const Catalog catalog;
  return catalog.items;
}

std::optional<std::variant<Key, Command>> function_from_name(std::string_view name) {
  std::string plain = plain_name(name);
  if (const auto alias = std::ranges::find(kAliases, plain, &std::pair<std::string_view, std::string_view>::first);
      alias != std::end(kAliases)) {
    plain = alias->second;
  }
  for (const NamedAction& item : named_actions()) {
    if (plain_name(item.name) == plain) {
      return item.function;
    }
  }
  return std::nullopt;
}

std::string short_key_name(Key key) {
  const NamedAction* const named = find_named(key);
  std::string_view name = named == nullptr ? "none" : named->name;
  for (const auto& [alias, target] : kAliases) {
    if (name.find(' ') != std::string_view::npos && target == name && alias.find(' ') == std::string_view::npos) {
      name = alias;
      break;
    }
  }
  return "[" + std::string(name) + "]";
}

Action parse_action(std::string_view text, bool controls) {
  text = ascii::trim(text);
  const std::string lower = ascii::lower(text);
  if (text.empty() || lower == "[none]") {
    return {};
  }
  if (text.starts_with('[') && text.ends_with(']')) {
    if (const auto function = function_from_name(text.substr(1, text.size() - 2))) {
      return std::visit([](auto value) { return Action(value); }, *function);
    }
  } else if (const char quote = text.front(); text.size() > 1 && (quote == '"' || quote == '\'')) {
    text.remove_prefix(1);
    if (text.ends_with(quote) && text != "'") {
      text.remove_suffix(1);
    }
    return TypeText{controls && quote == '"' ? read_controls(text) : std::string(text)};
  } else if (lower.starts_with("macro ")) {
    return RunMacro{std::string(ascii::trim(text.substr(6)))};
  } else if (lower.starts_with("ansi ")) {
    const std::string_view digits = ascii::trim(text.substr(5));
    unsigned value = 0;
    const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
    if (result.ec == std::errc{} && result.ptr == digits.data() + digits.size() && value < 0x100) {
      std::string out;
      append_utf8(out, from_ansi(static_cast<std::uint8_t>(value)));
      return TypeText{out};
    }
  }
  return UnknownAction{std::string(text)};
}

std::string action_text(const Action& action, bool controls) {
  const auto function = [](auto value) {
    const NamedAction* named = find_named(value);
    return named != nullptr ? "[" + std::string(named->name) + "]" : std::string("[none]");
  };
  return std::visit(Overloaded{[](std::monostate) { return std::string("[none]"); },
                               [controls](const TypeText& item) { return '"' + (controls ? write_controls(item.text) : item.text) + '"'; },
                               [](const RunMacro& item) { return "macro " + item.name; },
                               [](const UnknownAction& item) { return item.text; }, function},
                    action);
}

std::string action_label(const Action& action, bool controls) {
  const auto function = [](auto value) {
    const NamedAction* named = find_named(value);
    return std::string(named != nullptr ? named->label : "No function");
  };
  return std::visit(
      Overloaded{[](std::monostate) { return std::string("No function"); },
                 [controls](const TypeText& item) { return "Type " + action_text(item, controls); },
                 [](const RunMacro& item) { return "Play the macro " + item.name; },
                 [](const UnknownAction& item) { return item.text + " (not in this program)"; }, function},
      action);
}

}  // namespace openpcomm
