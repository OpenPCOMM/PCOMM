// SPDX-License-Identifier: AGPL-3.0-only
// Words on the screen that operate as buttons.
#pragma once

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "openpcomm/action.h"
#include "openpcomm/screen.h"

namespace openpcomm {

/// The words that are hotspots.
struct HotspotSettings {
  bool show = false;   ///< Show the hotspots as buttons. Then one click is sufficient.
  bool url = true;     ///< An address opens in the web browser.
  bool keys = true;    ///< The name of a function key, for example PF3 or F3=Exit, presses the key.
  bool macros = false; ///< The name of a macro plays it.
  bool words = false;  ///< Each other word goes to the cursor.
  bool enter = false;  ///< Each other place moves the cursor there and presses Enter.

  bool operator==(const HotspotSettings&) const = default;
};

/// A group of cells with a function.
struct Hotspot {
  CellRun place;
  std::string url;  ///< The address to open, or an empty text.
  Action action;    ///< The action, if there is no address.
  bool moves_cursor = false;  ///< Move the cursor to the click before the action.

  bool operator==(const Hotspot&) const = default;
};

/// Finds the hotspots of a screen.
class HotspotFinder {
 public:
  /// @param settings  The words that are hotspots.
  /// @param type      The type of keyboard of the session.
  /// @param macros    The names of the macros.
  HotspotFinder(const HotspotSettings& settings, KeyboardType type, std::span<const std::string> macros)
      : settings_(settings), type_(type), macros_(macros) {}

  /// Return the addresses, the function keys and the macros on a screen.
  std::vector<Hotspot> find_all(const Screen& screen) const;
  /// Return the hotspot at a place. This can also be a usual word.
  /// @param row     The row, from 0.
  /// @param column  The column, from 0.
  std::optional<Hotspot> find_at(const Screen& screen, int row, int column) const;

 private:
  void find_in_row(const std::u32string& text, int row, std::vector<Hotspot>& out) const;
  std::optional<Hotspot> read_word(const std::string& word) const;
  std::optional<Key> read_key(const std::string& word) const;

  const HotspotSettings& settings_;
  KeyboardType type_;
  std::span<const std::string> macros_;
};

}  // namespace openpcomm
