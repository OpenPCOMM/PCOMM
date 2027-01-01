// SPDX-License-Identifier: AGPL-3.0-only
// The buttons of the toolbar.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

#include "openpcomm/ini_file.h"
#include "openpcomm/keypad.h"

namespace openpcomm {

/// The buttons that the program has, in the order of their pictures.
enum class ToolbarPart : std::uint8_t {
  PrintScreen, Copy, Paste, Send, Receive, Display, Color, Map, Record, Stop, Play, Quit, Clipboard, Index,
  Separator,
};
inline constexpr int kToolbarParts = static_cast<int>(ToolbarPart::Separator) + 1;

/// Return the name of a part in the files.
std::string_view toolbar_part_name(ToolbarPart part);

/// What the buttons of the toolbar show.
enum class ToolbarStyle : std::uint8_t { PicturesAndText, Pictures, Text };

/// One part of the program, or a button with an action of the user.
using ToolbarItem = std::variant<ToolbarPart, ActionButton>;

/// The toolbar: its items from left to right.
struct ToolbarLayout {
  static constexpr int kMaxItems = 64;
  std::vector<ToolbarItem> items;

  bool operator==(const ToolbarLayout&) const = default;

  /// Return the toolbar that comes with the program.
  static ToolbarLayout standard();
  /// Read a toolbar file.
  /// @param type  The type of keyboard of the session.
  /// @return No value if a different program made the file.
  static std::optional<ToolbarLayout> read(const IniFile& file, KeyboardType type);
  /// Return the file for the toolbar.
  IniFile to_file(KeyboardType type) const;
};

}  // namespace openpcomm
