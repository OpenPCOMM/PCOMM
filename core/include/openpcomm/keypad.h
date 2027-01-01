// SPDX-License-Identifier: AGPL-3.0-only
// The buttons of the pop-up keypad.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/action.h"
#include "openpcomm/ini_file.h"

namespace openpcomm {

/// A button with an action. The keypad and the toolbar have such buttons.
struct ActionButton {
  std::string label;  ///< The text on the button, or an empty text for the name of the action.
  Action action;
  std::optional<std::uint32_t> color;  ///< 0xRRGGBB, or no value for the color of Windows.

  /// Return the text to show.
  std::string text() const;
  bool operator==(const ActionButton&) const = default;
};

/// The pop-up keypad: four pads with the same number of buttons.
struct Keypad {
  static constexpr int kPads = 4;
  static constexpr int kMaxRows = 10, kMaxColumns = 10;
  using Pad = std::vector<ActionButton>;

  /// Make a keypad with empty buttons.
  Keypad() { pads.fill(Pad(static_cast<std::size_t>(rows) * columns)); }

  int rows = 4;
  int columns = 3;
  std::array<Pad, kPads> pads;  ///< Each pad has rows * columns buttons, row after row.

  bool operator==(const Keypad&) const = default;

  /// Return the keypad that comes with the program.
  static Keypad standard(KeyboardType type);
  /// Read a keypad file.
  /// @param type  The type of keyboard of the session.
  /// @return No value if a different program made the file.
  static std::optional<Keypad> read(const IniFile& file, KeyboardType type);
  /// Return the file for the keypad.
  IniFile to_file(KeyboardType type) const;
  /// Change the number of buttons. The buttons stay in their row and column.
  void resize(int new_rows, int new_columns);
};

}  // namespace openpcomm
