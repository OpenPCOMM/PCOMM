// SPDX-License-Identifier: AGPL-3.0-only
// The places of the session windows that the user saved with a name.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "openpcomm/ini_file.h"

namespace openpcomm {

/// The place and the font of the window of one session.
struct WindowState {
  enum class Show : std::uint8_t { Normal, Minimized, Maximized };

  char letter = 'A';            ///< The letter of the session.
  std::array<int, 4> place{};   ///< Left, top, width and height of the normal window.
  Show show = Show::Normal;
  std::string font{};
  bool automatic_font = true;
  int font_height = 16;

  bool operator==(const WindowState&) const = default;
};

/// An arrangement of windows with a name.
struct WindowView {
  std::string name;
  std::vector<WindowState> windows;
  bool operator==(const WindowView&) const = default;
};

/// The views of a user. They are in one file.
class WindowViews {
 public:
  /// The largest number of views. Each is one item of a menu.
  static constexpr std::size_t kMax = 9;

  /// Read the file.
  static WindowViews read(const IniFile& file);
  /// Return the file.
  IniFile to_file() const;

  /// Return the views, in the order that the user saved them.
  const std::vector<WindowView>& all() const { return views_; }
  /// Find a view. The case of the name has no effect.
  /// @return nullptr if there is none.
  const WindowView* find(std::string_view name) const;
  /// Add a view, or replace the one with the same name.
  /// @return False if there are too many views.
  bool set(WindowView view);
  /// Remove a view.
  void remove(std::string_view name);

 private:
  std::vector<WindowView> views_;
};

}  // namespace openpcomm
