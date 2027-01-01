// SPDX-License-Identifier: AGPL-3.0-only
// The functions of the mouse buttons.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "openpcomm/action.h"
#include "openpcomm/ini_file.h"

namespace openpcomm {

/// A click with the other keys that are down at the same time.
struct MouseClick {
  MouseEvent::Button button = MouseEvent::Button::Left;
  bool twice = false;  ///< A double click.
  bool shift = false;
  bool control = false;
  auto operator<=>(const MouseClick&) const = default;
};

/// The function of each click. The right button shows the keypad, and the
/// left button has its usual functions.
class MouseMap {
 public:
  /// Read a mouse file.
  /// @param type  The type of keyboard of the session.
  /// @return No value if a different program made the file.
  static std::optional<MouseMap> read(const IniFile& file, KeyboardType type);
  /// Return the file for the map.
  IniFile to_file(KeyboardType type) const;

  /// Return the clicks that can have a function. A single left click always
  /// moves the cursor, thus it can have a function only with Ctrl.
  static const std::vector<MouseClick>& clicks();
  /// Return the name of a click for the user, for example Ctrl+Right button.
  static std::string name(const MouseClick& click);

  /// Return the function of a click, or nullptr if it has none.
  const Action* find(const MouseClick& click) const;
  /// Give a function to a click. An empty action removes it.
  void set(const MouseClick& click, Action action);
  bool operator==(const MouseMap&) const = default;

 private:
  std::map<MouseClick, Action> actions_{{{MouseEvent::Button::Right, false, false, false}, Command::ShowKeypad}};
};

}  // namespace openpcomm
