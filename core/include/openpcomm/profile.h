// SPDX-License-Identifier: AGPL-3.0-only
// The saved settings of a session and of a group of sessions.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "openpcomm/ini_file.h"
#include "openpcomm/screen.h"
#include "openpcomm/session.h"
#include "openpcomm/session3270.h"

namespace openpcomm {

/// How the cursor looks.
enum class CursorShape : std::uint8_t { Underline, HalfBlock, Block };
/// The lines through the cursor.
enum class RuleLines : std::uint8_t { None, Horizontal, Vertical, Cross };

/// The settings of a session window.
struct Appearance {
  using Colors = std::array<std::uint32_t, kColorCount>;

  std::string font = "Courier New";
  bool automatic_font = true;  ///< The font fills the window.
  int font_height = 16;        ///< The height in pixels, if it is not automatic.
  Colors colors = default_colors();  ///< Red, green and blue as 0xRRGGBB.
  CursorShape cursor = CursorShape::Underline;
  bool cursor_blink = true;
  RuleLines rule_lines = RuleLines::None;
  bool toolbar = true;
  bool status_bar = true;
  /// The place of the window: left, top, width and height. The width 0 is
  /// for a place that Windows selects.
  std::array<int, 4> window{};

  bool operator==(const Appearance&) const = default;

  /// Return the colors of a new session.
  static Colors default_colors();
};

/// The settings of one session. The file format is the one of the `.ws`
/// files that users already have. The settings that this format does not
/// have are in the section [OpenPCOMM].
struct Profile {
  std::string host;
  int port = 23;
  bool auto_connect = true;
  bool auto_reconnect = true;
  KeepAlive keep_alive;
  std::string lu_names;  ///< The names to try, with spaces between them.
  ScreenSize screen_size;
  int code_page = 37;
  bool tn3270e = true;
  Appearance appearance;

  bool operator==(const Profile& other) const;

  /// Read the settings of a file.
  static Profile read(const IniFile& file);
  /// Write the settings that are different from the ones in the file.
  void write(IniFile& file) const;
  /// Return the cause if this program cannot use a file, or an empty text.
  static std::string problem(const IniFile& file);

  /// Return the options for the session.
  Session3270::Options session_options() const;
};

/// A list of profiles that start together.
struct SessionGroup {
  std::vector<std::string> profiles;  ///< The paths of the files.

  /// Read a group file.
  static SessionGroup read(const IniFile& file);
  /// Return the file for the group.
  IniFile to_file() const;
};

}  // namespace openpcomm
