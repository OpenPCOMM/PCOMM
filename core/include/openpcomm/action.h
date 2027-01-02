// SPDX-License-Identifier: AGPL-3.0-only
// What a key, a button of the keypad or a step of a macro does.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

#include "openpcomm/keyboard.h"

namespace openpcomm {

/// The functions of the program that are not keys of the terminal.
enum class Command : std::uint8_t {
  Copy, CopyAppend, CopyLink, Cut, Paste, PasteNext, Undo, ClearText, SelectAll,
  // Make the selected block larger or smaller.
  MarkUp, MarkDown, MarkLeft, MarkRight,
  // Move the selected block without a change of its size.
  MoveMarkUp, MoveMarkDown, MoveMarkLeft, MoveMarkRight,
  Unmark,
  CursorShape, CursorBlink, RuleLines,
  PrintScreen,
  RecordMacro, PlayMacro, PauseMacro, StopMacro,
  ShowKeypad, NextSession, ResponseTime,
  FullScreen, MenuBar, PopupMenu,
  ScrollUp, ScrollDown,  ///< Show older or newer rows of a VT display.
};

/// Types text.
struct TypeText {
  std::string text;  ///< In UTF-8. A control character is only for a VT host.
  bool operator==(const TypeText&) const = default;
};
/// Plays a macro.
struct RunMacro {
  std::string name;  ///< The name of the file without the extension.
  bool operator==(const RunMacro&) const = default;
};
/// A function from a file that this program does not have. It does nothing,
/// but the file keeps its text.
struct UnknownAction {
  std::string text;
  bool operator==(const UnknownAction&) const = default;
};
/// One action. std::monostate is a key that does nothing.
using Action = std::variant<std::monostate, Key, Command, TypeText, RunMacro, UnknownAction>;

/// The keyboards that have a function, as bits.
enum KeyboardSet : std::uint8_t { kOn3270 = 1, kOn5250 = 2, kOnVt = 4, kOnFields = 3, kOnAll = 7 };

/// A function with its names.
struct NamedAction {
  std::string_view name;   ///< The name in the files, without the brackets.
  std::string_view label;  ///< The name for the user.
  std::variant<Key, Command> function;
  std::uint8_t keyboards;  ///< The keyboards that have the function, from KeyboardSet.
};

/// Return all functions. Function keys with numbers, for example PF1, are
/// in the list one by one.
std::span<const NamedAction> named_actions();
/// Find a function from its name in a file.
/// @param name  The name without the brackets. The case has no effect, and a
///              hyphen can be in the place of a space.
/// @return No value if there is no function with this name.
std::optional<std::variant<Key, Command>> function_from_name(std::string_view name);

/// Return the short name of a key for a program, for example [tab]. The
/// function above knows it.
std::string short_key_name(Key key);

/// Read an action of a keyboard file.
/// @param text      For example [enter], "text", 'x', ansi 5b or macro NAME.
/// @param controls  True for a VT keyboard. Then # and a letter in a text are
///                  a control character, for example #M, and ## is one #.
Action parse_action(std::string_view text, bool controls = false);
/// Return the text of an action for a file.
/// @param controls  True for a VT keyboard.
std::string action_text(const Action& action, bool controls = false);
/// Return the text of an action for the user.
/// @param controls  True for a VT keyboard.
std::string action_label(const Action& action, bool controls = false);

}  // namespace openpcomm
