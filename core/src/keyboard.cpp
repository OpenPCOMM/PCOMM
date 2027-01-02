// SPDX-License-Identifier: AGPL-3.0-only
#include "openpcomm/keyboard.h"

#include <algorithm>
#include <utility>

namespace openpcomm {

namespace {

constexpr std::pair<std::string_view, Key> kNames[] = {
    {"Enter", Key::Enter},
    {"Clear", Key::Clear},
    {"Attention", Key::Attention},
    {"SysReq", Key::SysReq},
    {"Reset", Key::Reset},
    {"Up", Key::Up},
    {"Down", Key::Down},
    {"Left", Key::Left},
    {"Right", Key::Right},
    {"Home", Key::Home},
    {"Tab", Key::Tab},
    {"BackTab", Key::BackTab},
    {"NewLine", Key::NewLine},
    {"Backspace", Key::Backspace},
    {"Delete", Key::Delete},
    {"Insert", Key::Insert},
    {"EraseEndOfField", Key::EraseEndOfField},
    {"EraseInput", Key::EraseInput},
    {"Duplicate", Key::Duplicate},
    {"FieldMark", Key::FieldMark},
    {"CursorSelect", Key::CursorSelect},
    {"FastUp", Key::FastUp},
    {"FastDown", Key::FastDown},
    {"FastLeft", Key::FastLeft},
    {"FastRight", Key::FastRight},
    {"NextWord", Key::NextWord},
    {"PreviousWord", Key::PreviousWord},
    {"EndOfField", Key::EndOfField},
    {"EraseField", Key::EraseField},
    {"DeleteWord", Key::DeleteWord},
    {"FieldExit", Key::FieldExit},
    {"FieldPlus", Key::FieldPlus},
    {"FieldMinus", Key::FieldMinus},
    {"Help", Key::Help},
    {"Print", Key::Print},
    {"RollUp", Key::RollUp},
    {"RollDown", Key::RollDown},
    {"TestRequest", Key::TestRequest},
    {"KeypadMinus", Key::KeypadMinus},
    {"KeypadComma", Key::KeypadComma},
    {"KeypadPeriod", Key::KeypadPeriod},
    {"KeypadEnter", Key::KeypadEnter},
    {"Keypad0", Key::Keypad0},
    {"Find", Key::Find},
    {"Select", Key::Select},
    {"PreviousScreen", Key::PreviousScreen},
    {"NextScreen", Key::NextScreen},
    {"Escape", Key::Escape},
    {"Compose", Key::Compose},
    {"Answerback", Key::Answerback},
    {"Break", Key::Break},
    {"HoldScreen", Key::HoldScreen},
    {"EditMode", Key::EditMode},
    {"ScreenReverse", Key::ScreenReverse},
    {"FieldReverse", Key::FieldReverse},
};

/// The keys with a number in their name.
constexpr struct {
  std::string_view prefix;
  Key first;  ///< The key with the number 1.
  int count;
} kNumbered[] = {
    {"Pf", Key::Pf1, 24},     {"Pa", Key::Pa1, 3},
    {"F", Key::F1, 20},       {"UserF", Key::UserF1, 20},
    {"KeypadPf", Key::KeypadPf1, 4}, {"Keypad", Key::Keypad1, 9},
};

/// Read the number of a function key.
/// @param name    The name, for example Pf12.
/// @param prefix  The letters before the number.
/// @param first   The key with the number 1.
/// @param count   The number of keys.
std::optional<Key> numbered_key(std::string_view name, std::string_view prefix, Key first, int count) {
  if (!name.starts_with(prefix)) {
    return std::nullopt;
  }
  name.remove_prefix(prefix.size());
  int number = 0;
  for (const char c : name) {
    if (c < '0' || c > '9' || name.size() > 2) {
      return std::nullopt;
    }
    number = number * 10 + c - '0';
  }
  return number >= 1 && number <= count ? std::optional(static_cast<Key>(static_cast<int>(first) + number - 1))
                                        : std::nullopt;
}

}  // namespace

std::optional<Key> key_from_name(std::string_view name) {
  for (const auto& group : kNumbered) {
    if (const auto key = numbered_key(name, group.prefix, group.first, group.count)) {
      return key;
    }
  }
  const auto found = std::ranges::find(kNames, name, &std::pair<std::string_view, Key>::first);
  return found == std::end(kNames) ? std::nullopt : std::optional(found->second);
}

std::string name_from_key(Key key) {
  for (const auto& group : kNumbered) {
    if (const int number = static_cast<int>(key) - static_cast<int>(group.first); number >= 0 && number < group.count) {
      return std::string(group.prefix) + std::to_string(number + 1);
    }
  }
  return std::string(std::ranges::find(kNames, key, &std::pair<std::string_view, Key>::second)->first);
}

}  // namespace openpcomm
