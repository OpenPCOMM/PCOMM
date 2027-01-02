// SPDX-License-Identifier: AGPL-3.0-only
// The functions of the keyboard and the state that the OIA shows.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace openpcomm {

/// The functions that a key can have.
enum class Key : std::uint8_t {
  Enter, Clear, Pa1, Pa2, Pa3,
  Pf1, Pf2, Pf3, Pf4, Pf5, Pf6, Pf7, Pf8, Pf9, Pf10, Pf11, Pf12,
  Pf13, Pf14, Pf15, Pf16, Pf17, Pf18, Pf19, Pf20, Pf21, Pf22, Pf23, Pf24,
  Attention, SysReq, Reset,
  Up, Down, Left, Right, Home, Tab, BackTab, NewLine,
  Backspace, Delete, Insert, EraseEndOfField, EraseInput,
  Duplicate, FieldMark, CursorSelect,
  // These keys move the cursor or erase text more than one position at a
  // time. The host does not know them.
  FastUp, FastDown, FastLeft, FastRight, NextWord, PreviousWord, EndOfField, EraseField, DeleteWord,
  // These keys are only on a 5250 keyboard.
  FieldExit, FieldPlus, FieldMinus, Help, Print, RollUp, RollDown, TestRequest,
  // These keys are only on a VT keyboard. On it, F15 is Help and F16 is Do.
  F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, F13, F14, F15, F16, F17, F18, F19, F20,
  // The same keys with Shift. They send the text that the host defined.
  UserF1, UserF2, UserF3, UserF4, UserF5, UserF6, UserF7, UserF8, UserF9, UserF10,
  UserF11, UserF12, UserF13, UserF14, UserF15, UserF16, UserF17, UserF18, UserF19, UserF20,
  KeypadPf1, KeypadPf2, KeypadPf3, KeypadPf4,
  Keypad0, Keypad1, Keypad2, Keypad3, Keypad4, Keypad5, Keypad6, Keypad7, Keypad8, Keypad9,
  KeypadMinus, KeypadComma, KeypadPeriod, KeypadEnter,
  Find, Select, PreviousScreen, NextScreen, Escape, Compose, Answerback, Break, HoldScreen,
  EditMode,  ///< Starts and stops local editing.
  // These keys are for code pages with Arabic or Hebrew.
  ScreenReverse,  ///< Shows the screen like a mirror image.
  FieldReverse,   ///< Changes the direction of the field of the cursor.
};

/// The last key of the type Key.
inline constexpr Key kLastKey = Key::FieldReverse;

/// Find a key from its name.
/// @param name  The name in the type Key, for example Pf3 or FieldExit.
/// @return No value if there is no key with this name.
std::optional<Key> key_from_name(std::string_view name);
/// Return the name of a key that key_from_name() knows.
std::string name_from_key(Key key);

/// The types of keyboards. Some keys have different functions on them.
enum class KeyboardType : std::uint8_t { Keyboard3270, Keyboard5250, KeyboardVt };

/// An event of a mouse button on the screen.
struct MouseEvent {
  /// The wheel is two buttons that only a VT session knows.
  enum class Button : std::uint8_t { Left, Right, Middle, WheelUp, WheelDown };
  enum class Action : std::uint8_t { Press, Release, DoubleClick };

  Button button = Button::Left;
  Action action = Action::Press;
  bool shift = false;
  int position = 0;  ///< The position on the screen, from 0.
};

/// The causes of a locked keyboard.
enum class Inhibit : std::uint8_t {
  None,
  NotConnected,    ///< There is no connection to a host.
  Wait,            ///< The host works on the last request.
  System,          ///< The host answered, but it did not unlock the keyboard.
  ProtectedField,  ///< The user typed in a protected field.
  NumericOnly,     ///< The user typed a letter in a numeric field.
  FieldFull,       ///< There is no space to insert a character.
  WrongSet,        ///< The field does not accept one-byte or two-byte characters.
  NotSupported,    ///< The key has no function here.
  Hold,            ///< The user stopped the display.
  OperatorError,   ///< The screen shows a line with an error.
};

/// The information of the operator information area (OIA).
struct OperatorInfo {
  /// The owner of the screen.
  enum class Owner : std::uint8_t { None, Text, Application, ControlPoint };

  Inhibit inhibit = Inhibit::NotConnected;
  Owner owner = Owner::None;
  bool insert = false;
  int row = 1;     ///< The row of the cursor, from 1.
  int column = 1;  ///< The column of the cursor, from 1.
  std::string lu_name;
  bool enhanced = false;  ///< True if the connection uses TN3270E.
  int error_code = 0;     ///< The number of the operator error, or 0.
  bool message_waiting = false;  ///< True if the host has a message for the user.
  int scrolled = 0;              ///< The number of old rows that the screen shows.
  bool editing = false;          ///< True while the user edits the screen before it goes to the host.
  bool compose = false;          ///< True while the user makes a character from two others.
  bool system_request = false;   ///< True while the system request line is open.

  bool operator==(const OperatorInfo&) const = default;
};

}  // namespace openpcomm
