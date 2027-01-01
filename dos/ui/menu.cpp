// SPDX-License-Identifier: AGPL-3.0-only
#include "menu.h"

#include <algorithm>
#include <cctype>

namespace openpcomm::dos {

namespace {

constexpr std::uint8_t kCheckMark = 0xfb;
constexpr int kBarStart = 2;

/// Return the column of a title in the menu bar.
int title_column(const std::vector<Menu>& menus, int menu) {
  int column = kBarStart;
  for (int i = 0; i < menu; ++i) {
    column += label_width(menus[i].title) + 2;
  }
  return column;
}

}  // namespace

// ---------------------------------------------------------------------------
// MenuBar

char MenuBar::letter_of(const KeyPress& key) {
  if (key.character != 0) {
    return static_cast<char>(std::tolower(key.character));
  }
  static constexpr struct {
    std::uint8_t first;
    std::string_view letters;
  } kRows[] = {{0x10, "qwertyuiop"}, {0x1e, "asdfghjkl"}, {0x2c, "zxcvbnm"}};
  for (const auto& row : kRows) {
    if (key.scan >= row.first && key.scan < row.first + row.letters.size()) {
      return row.letters[key.scan - row.first];
    }
  }
  return '\0';
}

MenuBar::MenuBar(std::vector<Menu> menus, int first) : menus_(std::move(menus)) { open(first); }

int MenuBar::find(const std::vector<Menu>& menus, char key) {
  const auto found = std::ranges::find(menus, key, [](const Menu& menu) { return label_key(menu.title); });
  return found == menus.end() || key == '\0' ? -1 : static_cast<int>(found - menus.begin());
}

/// Open a menu and select its first line.
void MenuBar::open(int menu) {
  const int count = static_cast<int>(menus_.size());
  open_ = (menu + count) % count;
  selected_ = -1;
  move(1);
}

/// Select the next line that is not a separator.
/// @param step  1 to go down, -1 to go up.
void MenuBar::move(int step) {
  const int count = static_cast<int>(items().size());
  for (int i = 0; i < count; ++i) {
    selected_ = (selected_ + step + count) % count;
    if (!items()[selected_].label.empty()) {
      return;
    }
  }
}

/// Do the function of a line.
void MenuBar::choose(int item) {
  if (item >= 0 && item < static_cast<int>(items().size()) && items()[item].enabled && items()[item].action) {
    close(items()[item].action);
  }
}

/// Return the place of the open menu.
Rect MenuBar::area() const {
  int label = 0, shortcut = 0;
  for (const MenuItem& item : items()) {
    label = std::max(label, label_width(item.label));
    shortcut = std::max(shortcut, static_cast<int>(item.shortcut.size()));
  }
  const int width = label + (shortcut > 0 ? shortcut + 2 : 0) + 6;
  return {1, title_column(menus_, open_) - 1, static_cast<int>(items().size()) + 2, width};
}

std::optional<Cursor> MenuBar::draw(Surface& surface) {
  surface.fill({0, 0, 1, surface.columns()}, {' ', style::kWindow});
  for (int i = 0; i < static_cast<int>(menus_.size()); ++i) {
    const int column = title_column(menus_, i);
    const bool is_open = i == open_;
    if (is_open) {
      surface.fill({0, column - 1, 1, label_width(menus_[i].title) + 2}, {' ', style::kSelected});
    }
    surface.label(0, column, menus_[i].title, is_open ? style::kSelected : style::kWindow,
                  is_open ? style::kSelected : style::kHotKey);
  }
  const Rect box = area();
  surface.window(box, "");
  for (int i = 0; i < static_cast<int>(items().size()); ++i) {
    const MenuItem& item = items()[i];
    const int row = box.row + 1 + i;
    if (item.label.empty()) {
      surface.fill({row, box.column + 1, 1, box.width - 2}, {0xc4, style::kWindow});
      continue;
    }
    std::uint8_t normal = item.enabled ? style::kWindow : style::kDisabled;
    std::uint8_t hot = item.enabled ? style::kHotKey : style::kDisabled;
    if (i == selected_) {
      normal = hot = style::kSelected;
      surface.fill({row, box.column + 1, 1, box.width - 2}, {' ', normal});
    }
    if (item.checked) {
      surface.put(row, box.column + 1, {kCheckMark, normal});
    }
    surface.label(row, box.column + 3, item.label, normal, hot);
    surface.text(row, box.column + box.width - 2 - static_cast<int>(item.shortcut.size()), item.shortcut, normal);
  }
  return std::nullopt;
}

void MenuBar::handle(const Event& event) {
  if (const auto* key = std::get_if<KeyPress>(&event)) {
    handle_key(*key);
  } else if (const auto* mouse = std::get_if<MouseInput>(&event)) {
    handle_mouse(*mouse);
  } else if (std::get<ModifierTap>(event) == ModifierTap::Alt) {
    close();
  }
}

void MenuBar::handle_key(const KeyPress& key) {
  switch (key.scan) {
    case scan::kEscape: close(); return;
    case scan::kLeft: open(open_ - 1); return;
    case scan::kRight: open(open_ + 1); return;
    case scan::kUp: move(-1); return;
    case scan::kDown: move(1); return;
    default: break;
  }
  if (key.character == '\r') {
    choose(selected_);
    return;
  }
  const char letter = letter_of(key);
  if (key.modifiers.alt) {
    if (const int menu = find(menus_, letter); menu >= 0) {
      open(menu);
    }
    return;
  }
  const auto found = std::ranges::find(items(), letter, [](const MenuItem& item) { return label_key(item.label); });
  if (letter != '\0' && found != items().end()) {
    choose(static_cast<int>(found - items().begin()));
  }
}

void MenuBar::handle_mouse(const MouseInput& mouse) {
  if (mouse.button != MouseEvent::Button::Left) {
    return;
  }
  const bool press = mouse.action != MouseEvent::Action::Release;
  if (mouse.row == 0) {
    for (int i = 0; press && i < static_cast<int>(menus_.size()); ++i) {
      if (Rect{0, title_column(menus_, i) - 1, 1, label_width(menus_[i].title) + 2}.contains(0, mouse.column)) {
        open(i);
      }
    }
    return;
  }
  const Rect box = area();
  if (!box.contains(mouse.row, mouse.column)) {
    // The release of the button that opened the menu is not in the menu.
    if (press) {
      close();
    }
    return;
  }
  const int item = mouse.row - box.row - 1;
  if (item >= 0 && item < static_cast<int>(items().size()) && !items()[item].label.empty()) {
    selected_ = item;
    if (!press) {
      choose(item);
    }
  }
}

// ---------------------------------------------------------------------------
// ListWindow

ListWindow::ListWindow(std::string title, std::vector<std::string> lines, Choose choose, int selected)
    : title_(std::move(title)), lines_(std::move(lines)), choose_(std::move(choose)), selected_(selected) {}

std::optional<Cursor> ListWindow::draw(Surface& surface) {
  const int count = static_cast<int>(lines_.size());
  std::size_t width = title_.size() + 2;
  for (const std::string& line : lines_) {
    width = std::max(width, line.size());
  }
  area_ = center(surface, std::min(count + 2, surface.rows() - 4),
                 std::min(static_cast<int>(width) + 4, surface.columns() - 4));
  const int visible = area_.height - 2;
  top_ = choose_ ? std::clamp(top_, selected_ - visible + 1, selected_) : top_;
  top_ = std::clamp(top_, 0, std::max(count - visible, 0));
  surface.window(area_, title_);
  for (int i = 0; i < visible && top_ + i < count; ++i) {
    const bool is_selected = choose_ && top_ + i == selected_;
    const std::uint8_t attribute = is_selected ? style::kSelected : style::kWindow;
    surface.fill({area_.row + 1 + i, area_.column + 1, 1, area_.width - 2}, {' ', attribute});
    surface.text(area_.row + 1 + i, area_.column + 2, lines_[top_ + i], attribute, area_.width - 4);
  }
  // Arrows show that there are more lines.
  if (top_ > 0) {
    surface.put(area_.row + 1, area_.column + area_.width - 1, {0x1e, style::kWindow});
  }
  if (top_ + visible < count) {
    surface.put(area_.row + visible, area_.column + area_.width - 1, {0x1f, style::kWindow});
  }
  return std::nullopt;
}

/// Select a line. Without a function, move the lines.
void ListWindow::select(int line) {
  const int last = std::max(static_cast<int>(lines_.size()) - 1, 0);
  (choose_ ? selected_ : top_) = std::clamp(line, 0, last);
}

/// Use the selected line.
void ListWindow::choose() {
  if (!choose_ || lines_.empty()) {
    close();
    return;
  }
  close([choose = choose_, line = selected_] { choose(line); });
}

void ListWindow::handle(const Event& event) {
  const int current = choose_ ? selected_ : top_;
  const int page = std::max(area_.height - 3, 1);
  if (const auto* key = std::get_if<KeyPress>(&event)) {
    switch (key->scan) {
      case scan::kEscape: close(); break;
      case scan::kUp: select(current - 1); break;
      case scan::kDown: select(current + 1); break;
      case scan::kPageUp: select(current - page); break;
      case scan::kPageDown: select(current + page); break;
      case scan::kHome: select(0); break;
      case scan::kEnd: select(static_cast<int>(lines_.size())); break;
      default:
        if (key->character == '\r') {
          choose();
        }
    }
  } else if (const auto* mouse = std::get_if<MouseInput>(&event);
             mouse != nullptr && mouse->button == MouseEvent::Button::Left &&
             mouse->action != MouseEvent::Action::Release) {
    const int line = mouse->row - area_.row - 1;
    if (!area_.contains(mouse->row, mouse->column)) {
      close();
    } else if (mouse->column == area_.column + area_.width - 1) {
      // The right side of the frame is a simple scroll bar.
      select(current + (line < area_.height / 2 ? -page : page));
    } else if (line >= 0 && line < area_.height - 2 && choose_) {
      select(top_ + line);
      if (mouse->action == MouseEvent::Action::DoubleClick) {
        choose();
      }
    }
  }
}

}  // namespace openpcomm::dos
