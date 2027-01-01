// SPDX-License-Identifier: AGPL-3.0-only
#include "program_menu.h"

#include <algorithm>
#include <utility>

#include "app.h"
#include "session_frame.h"
#include "text.h"

namespace openpcomm {

namespace {

/// Return a handle of a menu as a number. Windows uses only 32 bits of it.
std::uint32_t number_of(HMENU menu) { return static_cast<std::uint32_t>(reinterpret_cast<ULONG_PTR>(menu)); }

}  // namespace

ProgramMenu::ProgramMenu(SessionFrame& frame) : frame_(frame), bar_(frame.GetMenu()->m_hMenu) {
  frame_.set_program_menu_handler([this](UINT id) { selected(id); });
}

ProgramMenu::~ProgramMenu() {
  if (active()) {
    frame_.set_program_menu_handler({});
    for (int place = GetMenuItemCount(bar_) - 1; place >= 0; --place) {
      if (is_own(bar_, place)) {
        RemoveMenu(bar_, static_cast<UINT>(place), MF_BYPOSITION);
      }
    }
    frame_.DrawMenuBar();
  }
  for (const HMENU popup : popups_) {
    // The window deletes its menus when it closes.
    if (IsMenu(popup)) {
      DestroyMenu(popup);
    }
  }
}

bool ProgramMenu::active() { return app().is_active(&frame_); }

void ProgramMenu::enable(bool enable) {
  if (active()) {
    frame_.EnableWindow(enable);
  }
}

std::uint32_t ProgramMenu::create() {
  const HMENU popup = active() ? CreatePopupMenu() : nullptr;
  if (popup != nullptr) {
    popups_.push_back(popup);
  }
  return number_of(popup);
}

/// Return a popup menu that this program made, or a null pointer.
HMENU ProgramMenu::own_popup(std::uint32_t number) const {
  const auto found = std::ranges::find(popups_, number, number_of);
  return found == popups_.end() ? nullptr : *found;
}

/// Return the command of the window for a command of the program.
/// @return 0 if there are too many.
UINT ProgramMenu::add_command(HMENU menu, std::uint32_t number) {
  for (UINT id = ID_PROGRAM_MENU_FIRST; id <= ID_PROGRAM_MENU_LAST; ++id) {
    if (commands_.try_emplace(id, menu, number).second) {
      return id;
    }
  }
  return 0;
}

/// Find the item that a change is for.
/// @return Its position, or -1 if there is none.
int ProgramMenu::place_of(HMENU menu, const DdeMenuChange& change) const {
  const int count = GetMenuItemCount(menu);
  for (int place = 0; place < count; ++place) {
    if (change.by_position) {
      if (static_cast<std::uint32_t>(place) == change.place) {
        return place;
      }
      continue;
    }
    const HMENU popup = GetSubMenu(menu, place);
    const auto command = commands_.find(GetMenuItemID(menu, place));
    if (popup != nullptr ? number_of(popup) == change.place
                         : command != commands_.end() && command->second.number == change.place) {
      return place;
    }
  }
  return -1;
}

/// Return true if the program added an item.
bool ProgramMenu::is_own(HMENU menu, int place) const {
  return menu != bar_ || own_popup(number_of(GetSubMenu(menu, place))) != nullptr ||
         commands_.contains(GetMenuItemID(menu, place));
}

bool ProgramMenu::change(const DdeMenuChange& change) {
  using enum DdeMenuChange::Kind;
  const HMENU menu = !active() ? nullptr : change.menu == 0 ? bar_ : own_popup(change.menu);
  if (menu == nullptr) {
    return false;
  }
  const bool adds = change.kind == Insert || change.kind == Append;
  const int place = change.kind == Append ? GetMenuItemCount(menu) : place_of(menu, change);
  // The program can add an item before one of the emulator.
  if (place < 0 || (!adds && !is_own(menu, place))) {
    return false;
  }
  const UINT at = static_cast<UINT>(place);
  const UINT old = adds ? 0 : GetMenuItemID(menu, place);

  bool good = false;
  if (change.kind == Delete || change.kind == Remove) {
    const HMENU popup = GetSubMenu(menu, place);
    good = (change.kind == Delete ? DeleteMenu(menu, at, MF_BYPOSITION) : RemoveMenu(menu, at, MF_BYPOSITION)) != FALSE;
    if (good && change.kind == Delete) {
      std::erase(popups_, popup);
    }
  } else {
    const HMENU popup = own_popup(change.command);
    const bool has_popup = popup != nullptr && popup != menu;
    const UINT id = change.separator || has_popup ? 0 : add_command(menu, change.command);
    if (!change.separator && !has_popup && id == 0) {
      return false;
    }
    // The values of the program are the values of Windows.
    const UINT flags = MF_BYPOSITION | static_cast<UINT>(change.state) |
                       (change.separator ? MF_SEPARATOR : has_popup ? MF_POPUP : MF_STRING);
    const UINT_PTR item = has_popup ? reinterpret_cast<UINT_PTR>(popup) : id;
    const CString text = utf8_to_window(to_utf8(from_ansi(change.text)));
    const HMENU replaced = adds ? nullptr : GetSubMenu(menu, place);
    if (replaced != nullptr && replaced != popup) {
      std::erase(popups_, replaced);  // Windows deletes it.
    }
    if (replaced != nullptr && replaced == popup) {
      // Windows would delete the popup menu of the item, thus remove it first.
      good = RemoveMenu(menu, at, MF_BYPOSITION) && InsertMenu(menu, at, flags, item, text);
    } else {
      good = (adds ? InsertMenu(menu, at, flags, item, text) : ModifyMenu(menu, at, flags, item, text)) != FALSE;
    }
    if (!good) {
      commands_.erase(id);
    }
  }
  if (good) {
    commands_.erase(old);
    std::erase_if(commands_, [](const auto& item) { return !IsMenu(item.second.menu); });
  }
  if (menu == bar_) {
    frame_.DrawMenuBar();
  }
  return good;
}

/// Tell the program which command the user selected.
void ProgramMenu::selected(UINT id) {
  if (const auto found = commands_.find(id); found != commands_.end() && on_select_) {
    on_select_(found->second.number);
  }
}

}  // namespace openpcomm
