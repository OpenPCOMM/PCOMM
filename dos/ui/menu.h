// SPDX-License-Identifier: AGPL-3.0-only
// The menu bar and the list window.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "layer.h"

namespace openpcomm::dos {

/// One line of a menu. A line without a label is a separator.
struct MenuItem {
  std::string label;     ///< The character after "&" is the hot key.
  Layer::Action action;  ///< The function of the line.
  std::string shortcut;  ///< The key that does the same without the menu.
  bool enabled = true;
  bool checked = false;
};

/// One menu of the menu bar.
struct Menu {
  std::string title;  ///< The character after "&" is the hot key.
  std::vector<MenuItem> items;
};

/// The menu bar on the first row, with one open menu.
class MenuBar : public Layer {
 public:
  /// @param menus  The menus.
  /// @param open   The number of the menu to open first.
  MenuBar(std::vector<Menu> menus, int open);

  std::optional<Cursor> draw(Surface& surface) override;
  void handle(const Event& event) override;

  /// Return the letter of a key without a case, or 0. The BIOS gives no
  /// character for Alt and a letter, thus the function uses the scan code.
  static char letter_of(const KeyPress& key);
  /// Return the number of the menu with a hot key, or -1.
  static int find(const std::vector<Menu>& menus, char key);

 private:
  void handle_key(const KeyPress& key);
  void handle_mouse(const MouseInput& mouse);
  void open(int menu);
  void move(int step);
  void choose(int item);
  Rect area() const;
  const std::vector<MenuItem>& items() const { return menus_[open_].items; }

  std::vector<Menu> menus_;
  int open_ = 0;
  int selected_ = 0;
};

/// A window with a list of lines. The user selects one.
class ListWindow : public Layer {
 public:
  using Choose = std::function<void(int)>;

  /// @param title     The title of the window.
  /// @param lines     The lines.
  /// @param choose    The function that gets the number of the line. Without
  ///                  a function, the window only shows the lines.
  /// @param selected  The first line to select.
  ListWindow(std::string title, std::vector<std::string> lines, Choose choose, int selected = 0);

  std::optional<Cursor> draw(Surface& surface) override;
  void handle(const Event& event) override;

 private:
  void select(int line);
  void choose();

  std::string title_;
  std::vector<std::string> lines_;
  Choose choose_;
  int selected_;
  int top_ = 0;
  Rect area_;  ///< The place at the last draw, for the mouse.
};

}  // namespace openpcomm::dos
